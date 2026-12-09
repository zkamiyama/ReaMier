// SPDX-License-Identifier: Unlicense
#include "video_source.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "reaper_plugin.h"
#include "../WDL/lineparse.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

namespace reamier::host {
namespace {

constexpr const char* source_type = "REAMIER_VIDEO";
using NativeFactory = PCM_source* (*)(const char*);
using RegisterFunction = int (*)(const char*, void*);
NativeFactory native_factory = nullptr;
RegisterFunction host_register = nullptr;

// Confine each native loader to its own SOURCE even if it reads until EOF.
// Never expose the wrapper terminator, Take FX or later Items to that loader.
// Also drain an incompletely consumed chunk before returning to the host parser.
class SourceLoadContext final : public ProjectStateContext {
public:
    explicit SourceLoadContext(ProjectStateContext& parent) : parent_(parent) {}
    SourceLoadContext(const SourceLoadContext&) = delete;
    SourceLoadContext& operator=(const SourceLoadContext&) = delete;
    ~SourceLoadContext() override { finish(); }

    void AddLine(const char*, ...) override {} // This context is read-only.
    int GetLine(char* output, int capacity) override {
        if (depth_ == 0) return -1;
        const int result = parent_.GetLine(output, capacity);
        if (result != 0) return result;
        const char* token = output + std::strspn(output, " \t");
        if (*token == '<') ++depth_;
        else if (*token == '>') --depth_;
        return 0;
    }
    INT64 GetOutputSize() override { return parent_.GetOutputSize(); }
    int GetTempFlag() override { return parent_.GetTempFlag(); }
    void SetTempFlag(int value) override { parent_.SetTempFlag(value); }

    bool finish() {
        char line[65536];
        while (depth_ != 0 && GetLine(line, static_cast<int>(sizeof(line))) == 0) {}
        return depth_ == 0;
    }

private:
    ProjectStateContext& parent_;
    int depth_ = 1;
};

// The native source stays private. In particular GetSource and Extended must not
// expose its video decoder to REAPER's standard video compositor.
class VideoSource final : public PCM_source {
public:
    VideoSource(std::unique_ptr<PCM_source> native, NativeFactory factory)
        : native_(std::move(native)), factory_(factory) {}

    PCM_source* native_source() const noexcept { return native_.get(); }
    PCM_source* release_native() noexcept { return native_.release(); }

    PCM_source* Duplicate() override {
        if (!native_) return nullptr;
        std::unique_ptr<PCM_source> copy(native_->Duplicate());
        if (!copy) return nullptr;
        return new VideoSource(std::move(copy), factory_);
    }

    bool IsAvailable() override { return native_ && native_->IsAvailable(); }
    void SetAvailable(bool available) override {
        if (native_) native_->SetAvailable(available);
    }
    const char* GetType() override { return source_type; }
    const char* GetFileName() override { return native_ ? native_->GetFileName() : nullptr; }
    bool SetFileName(const char* filename) override {
        return native_ && native_->SetFileName(filename);
    }
    PCM_source* GetSource() override { return nullptr; }
    int GetNumChannels() override { return 2; }
    double GetSampleRate() override { return 0.0; }
    double GetLength() override { return native_ ? native_->GetLength() : 0.0; }
    double GetLengthBeats() override { return native_ ? native_->GetLengthBeats() : -1.0; }
    int GetBitsPerSample() override { return native_ ? native_->GetBitsPerSample() : 0; }
    double GetPreferredPosition() override {
        return native_ ? native_->GetPreferredPosition() : -1.0;
    }
    int PropertiesWindow(HWND) override { return 0; }

    void GetSamples(PCM_source_transfer_t* block) override {
        if (!block) return;
        block->samples_out = 0;
        block->approximate_playback_latency = 0.0;
        if (!block->samples || block->length <= 0 || block->nch <= 0) return;
        const auto frames = static_cast<std::size_t>(block->length);
        const auto channels = static_cast<std::size_t>(block->nch);
        if (frames > std::numeric_limits<std::size_t>::max() / channels) return;
        std::fill_n(block->samples, frames * channels, ReaSample{0});
        block->samples_out = block->length;
        // MIDI_eventlist may be a shared accumulator. Do not add or erase events.
    }

    void GetPeakInfo(PCM_source_peaktransfer_t* block) override {
        if (!block) return;
        if (native_) {
            native_->GetPeakInfo(block);
        } else {
            block->peaks_out = 0;
            block->peaks_minvals_used = 0;
            block->extra_requested_data_out = 0;
            block->extra_requested_data_out2 = 0;
        }
    }

    void SaveState(ProjectStateContext* context) override {
        if (!context) return;
        context->AddLine("VERSION 1");
        if (native_) {
            // The source owns its entire state, including nested SECTION/reverse
            // sources and decoder options. Do not reconstruct it from FILE alone.
            context->AddLine("<SOURCE %s", native_->GetType());
            native_->SaveState(context);
            context->AddLine(">");
        }
    }

    int LoadState(const char* first_line, ProjectStateContext* context) override {
        if (!first_line || !context || !factory_) return -1;
        LineParser parser;
        // REAPER may already have tokenized this line in place before dispatch:
        // actual Undo/Redo calls expose only "<SOURCE" here. The registered
        // factory has selected this source type; accept both host forms.
        if (parser.parse(first_line) || parser.getnumtokens() < 1 ||
            std::strcmp(parser.gettoken_str(0), "<SOURCE") != 0 ||
            (parser.getnumtokens() > 1 &&
             std::strcmp(parser.gettoken_str(1), source_type) != 0)) return -1;

        SourceLoadContext wrapper_context(*context);

        bool version_seen = false;
        std::unique_ptr<PCM_source> replacement;
        int skipped_depth = 0;
        char line[65536];
        while (wrapper_context.GetLine(line, static_cast<int>(sizeof(line))) == 0) {
            if (parser.parse(line)) return -1;
            if (parser.getnumtokens() == 0) continue;
            const char* token = parser.gettoken_str(0);
            if (skipped_depth > 0) {
                if (*token == '<') ++skipped_depth;
                else if (*token == '>') --skipped_depth;
                continue;
            }
            if (std::strcmp(token, ">") == 0) {
                if (!version_seen || !replacement) return -1;
                native_ = std::move(replacement);
                return 0;
            }
            if (std::strcmp(token, "VERSION") == 0) {
                if (version_seen || parser.getnumtokens() != 2 ||
                    std::strcmp(parser.gettoken_str(1), "1") != 0) return -1;
                version_seen = true;
            } else if (std::strcmp(token, "<SOURCE") == 0) {
                if (replacement || parser.getnumtokens() < 2 ||
                    std::strcmp(parser.gettoken_str(1), source_type) == 0) return -1;
                replacement.reset(factory_(parser.gettoken_str(1)));
                if (!replacement) return -1;
                SourceLoadContext nested(static_cast<ProjectStateContext&>(wrapper_context));
                const int loaded = replacement->LoadState(line, &nested);
                if (!nested.finish() || loaded < 0) return -1;
            } else if (*token == '<') {
                skipped_depth = 1;
            }
        }
        // Failed/incomplete loads leave the previously owned source untouched.
        return -1;
    }

    void Peaks_Clear(bool delete_file) override {
        if (native_) native_->Peaks_Clear(delete_file);
    }
    int PeaksBuild_Begin() override { return native_ ? native_->PeaksBuild_Begin() : 0; }
    int PeaksBuild_Run() override { return native_ ? native_->PeaksBuild_Run() : 0; }
    void PeaksBuild_Finish() override {
        if (native_) native_->PeaksBuild_Finish();
    }

    int Extended(int call, void* first, void* second, void* third) override {
        if (call == PCM_SOURCE_EXT_NOAUDIO) {
            if (first) *static_cast<int*>(first) = 0; // Not an audio-only video container.
            return 1;
        }
        switch (call) {
        case PCM_SOURCE_EXT_GETMETADATA:
        case PCM_SOURCE_EXT_ENUMMETADATA:
        case PCM_SOURCE_EXT_GETINFOSTRING:
        case PCM_SOURCE_EXT_GETTITLE:
        case PCM_SOURCE_EXT_GETBITRATE:
            return native_ ? native_->Extended(call, first, second, third) : 0;
        default:
            return 0;
        }
    }

private:
    std::unique_ptr<PCM_source> native_;
    NativeFactory factory_;
};

VideoSource* as_video_source(PCM_source* source) noexcept {
    if (!source) return nullptr;
    const char* type = source->GetType();
    // REAPER's native objects need not expose RTTI. This reserved type is only
    // produced by our registered factory, so do not dynamic_cast host objects.
    return type && std::strcmp(type, source_type) == 0 ? static_cast<VideoSource*>(source) : nullptr;
}

PCM_source* create_from_type(const char* type, int) {
    if (!type || std::strcmp(type, source_type) != 0) return nullptr;
    return new VideoSource(nullptr, native_factory);
}
PCM_source* create_from_file(const char*, int) { return nullptr; }
const char* enumerate_extensions(int, const char** description) {
    if (description) *description = nullptr;
    return nullptr;
}
pcmsrc_register_t registration{create_from_type, create_from_file, enumerate_extensions};

} // namespace

bool register_video_source(reaper_plugin_info_t* info) {
    if (!info || !info->Register || !info->GetFunc) return false;
    if (host_register) return host_register == info->Register;
    auto factory = reinterpret_cast<NativeFactory>(info->GetFunc("PCM_Source_CreateFromType"));
    if (!factory) return false;
    native_factory = factory;
    if (!info->Register("pcmsrc", &registration)) {
        native_factory = nullptr;
        return false;
    }
    host_register = info->Register;
    return true;
}

void unregister_video_source(reaper_plugin_info_t* info) {
    if (!host_register || (info && info->Register != host_register)) return;
    host_register("-pcmsrc", &registration);
    host_register = nullptr;
    native_factory = nullptr;
}

PCM_source* wrap_video_source(PCM_source* owned_native) {
    if (!owned_native || as_video_source(owned_native)) return owned_native;
    std::unique_ptr<PCM_source> native(owned_native);
    return new VideoSource(std::move(native), native_factory);
}

PCM_source* native_video_source(PCM_source* source) noexcept {
    const auto* wrapper = as_video_source(source);
    return wrapper ? wrapper->native_source() : nullptr;
}

PCM_source* release_native_video_source(PCM_source* source) {
    auto* wrapper = as_video_source(source);
    if (!wrapper) return source;
    auto* native = wrapper->release_native();
    delete wrapper;
    return native;
}

} // namespace reamier::host
