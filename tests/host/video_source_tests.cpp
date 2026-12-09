// SPDX-License-Identifier: Unlicense
#include "video_source.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "reaper_plugin.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace reamier::host;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class MemoryContext final : public ProjectStateContext {
public:
    std::vector<std::string> lines;
    std::size_t next = 0;

    void AddLine(const char* format, ...) override {
        va_list arguments;
        va_start(arguments, format);
        va_list count_arguments;
        va_copy(count_arguments, arguments);
        const auto length = std::vsnprintf(nullptr, 0, format, count_arguments);
        va_end(count_arguments);
        if (length < 0) {
            va_end(arguments);
            throw std::runtime_error("format failed");
        }
        std::vector<char> line(static_cast<std::size_t>(length) + 1);
        std::vsnprintf(line.data(), line.size(), format, arguments);
        va_end(arguments);
        lines.emplace_back(line.data());
    }
    int GetLine(char* output, int capacity) override {
        if (next == lines.size() || capacity <= 0) return -1;
        const auto& line = lines[next++];
        if (line.size() >= static_cast<std::size_t>(capacity)) return -1;
        std::memcpy(output, line.c_str(), line.size() + 1);
        return 0;
    }
    INT64 GetOutputSize() override {
        INT64 result = 0;
        for (const auto& line : lines) result += static_cast<INT64>(line.size() + 1);
        return result;
    }
    int GetTempFlag() override { return temporary_; }
    void SetTempFlag(int value) override { temporary_ = value; }

private:
    int temporary_ = 0;
};

int live_sources = 0;
int destroyed_sources = 0;

class MockSource final : public PCM_source {
public:
    explicit MockSource(std::string type = "MOCK_SECTION") : type_(std::move(type)) { ++live_sources; }
    ~MockSource() override { --live_sources; ++destroyed_sources; }

    std::vector<std::string> state{
        "STARTPOS 1.25", "LENGTH 7.75", "OVERLAP 0.005", "MODE 3",
        "<SOURCE VIDEO", "FILE \"folder/clip with spaces.mov\"", "VIDEO_STREAM 2",
        "DECODER_OPTIONS 17 3 \"keep this\"", ">"
    };
    std::string filename = "folder/clip with spaces.mov";
    std::string loaded_header;
    bool available = true;
    int audio_calls = 0;
    int peak_calls = 0;
    int parent_calls = 0;
    int extended_calls = 0;
    int last_extended_call = 0;
    int begin_calls = 0;
    int run_calls = 0;
    int finish_calls = 0;
    int lines_after_source = 0;
    bool clear_deleted_file = false;

    PCM_source* Duplicate() override {
        auto result = std::make_unique<MockSource>(type_);
        result->state = state;
        result->filename = filename;
        result->available = available;
        return result.release();
    }
    bool IsAvailable() override { return available; }
    void SetAvailable(bool value) override { available = value; }
    const char* GetType() override { return type_.c_str(); }
    const char* GetFileName() override { return filename.c_str(); }
    bool SetFileName(const char* value) override { filename = value; return true; }
    PCM_source* GetSource() override { ++parent_calls; return this; }
    int GetNumChannels() override { return 8; }
    double GetSampleRate() override { return 48000; }
    double GetLength() override { return 7.75; }
    double GetLengthBeats() override { return 12; }
    int GetBitsPerSample() override { return 24; }
    double GetPreferredPosition() override { return 10; }
    int PropertiesWindow(HWND) override { return 99; }
    void GetSamples(PCM_source_transfer_t*) override { ++audio_calls; }
    void GetPeakInfo(PCM_source_peaktransfer_t* block) override {
        ++peak_calls;
        block->peaks_out = 1;
        block->peaks[0] = 0.75;
    }
    void SaveState(ProjectStateContext* context) override {
        for (const auto& line : state) context->AddLine("%s", line.c_str());
    }
    int LoadState(const char* first, ProjectStateContext* context) override {
        std::vector<std::string> replacement;
        int depth = 1;
        char line[4096];
        while (context->GetLine(line, sizeof(line)) == 0) {
            const auto* token = line + std::strspn(line, " \t");
            if (*token == '<') ++depth;
            else if (*token == '>') --depth;
            if (depth == 0) {
                state = std::move(replacement);
                loaded_header = first;
                if (type_ == "MOCK_READ_TO_EOF") {
                    while (context->GetLine(line, sizeof(line)) == 0) ++lines_after_source;
                }
                return 0;
            }
            replacement.emplace_back(line);
        }
        return -1;
    }
    void Peaks_Clear(bool value) override { clear_deleted_file = value; }
    int PeaksBuild_Begin() override { ++begin_calls; return 1; }
    int PeaksBuild_Run() override { ++run_calls; return 2; }
    void PeaksBuild_Finish() override { ++finish_calls; }
    int Extended(int call, void*, void*, void*) override {
        ++extended_calls;
        last_extended_call = call;
        return 23;
    }

private:
    std::string type_;
};

pcmsrc_register_t* registered_factory = nullptr;
int registration_balance = 0;

int register_host(const char* name, void* value) {
    if (std::strcmp(name, "pcmsrc") == 0) {
        check(!registered_factory, "factory registered twice");
        registered_factory = static_cast<pcmsrc_register_t*>(value);
        ++registration_balance;
        return 1;
    }
    if (std::strcmp(name, "-pcmsrc") == 0) {
        check(value == registered_factory, "unregistered a different factory");
        registered_factory = nullptr;
        --registration_balance;
        return 1;
    }
    return 0;
}

PCM_source* create_native(const char* type) {
    if (std::strcmp(type, "MOCK_SECTION") != 0 &&
        std::strcmp(type, "MOCK_READ_TO_EOF") != 0) return nullptr;
    return new MockSource(type);
}

void* get_host_function(const char* name) {
    return std::strcmp(name, "PCM_Source_CreateFromType") == 0
        ? reinterpret_cast<void*>(create_native) : nullptr;
}

void silence_and_video_isolation() {
    auto* native = new MockSource;
    std::unique_ptr<PCM_source> wrapper(wrap_video_source(native));
    check(native_video_source(wrapper.get()) == native, "native accessor lost the original source");
    check(wrap_video_source(wrapper.get()) == wrapper.get(), "double wrap added another layer");
    check(wrapper->GetSource() == nullptr && native->parent_calls == 0,
          "host traversal exposed the native video source");
    check(std::strcmp(wrapper->GetType(), "REAMIER_VIDEO") == 0, "wrapper type changed");
    check(wrapper->GetNumChannels() == 2 && wrapper->GetSampleRate() == 0,
          "wrapper must report silent stereo");

    std::vector<ReaSample> samples(64 * 12 + 2, 5);
    PCM_source_transfer_t block{};
    block.length = 64;
    block.nch = 12;
    block.samples = samples.data() + 1;
    block.approximate_playback_latency = 9;
    wrapper->GetSamples(&block);
    check(block.samples_out == 64 && block.approximate_playback_latency == 0,
          "silence did not fill the requested frame count");
    check(std::all_of(samples.begin() + 1, samples.end() - 1,
                      [](ReaSample value) { return value == 0; }), "audio escaped on an output channel");
    check(samples.front() == 5 && samples.back() == 5, "silence overwrote buffer boundaries");
    check(native->audio_calls == 0, "wrapper decoded native audio");
    block.length = -1;
    wrapper->GetSamples(&block);
    check(block.samples_out == 0, "invalid audio block was accepted");

    int audio_only = 1;
    check(wrapper->Extended(PCM_SOURCE_EXT_NOAUDIO, &audio_only, nullptr, nullptr) == 1 && audio_only == 0,
          "wrapper claimed to contain audio");
    for (int call : {PCM_SOURCE_EXT_GETIMAGE, PCM_SOURCE_EXT_ISABNORMALAUDIO,
                    PCM_SOURCE_EXT_WRITE_METADATA, PCM_SOURCE_EXT_SETITEMCONTEXT, 0x12345678}) {
        check(wrapper->Extended(call, nullptr, nullptr, nullptr) == 0, "non-metadata extension was forwarded");
    }
    check(native->extended_calls == 0, "native video or stateful hooks escaped the wrapper");
    check(wrapper->Extended(PCM_SOURCE_EXT_GETMETADATA, nullptr, nullptr, nullptr) == 23 &&
          native->last_extended_call == PCM_SOURCE_EXT_GETMETADATA, "safe metadata became unavailable");

    ReaSample peaks[2]{};
    PCM_source_peaktransfer_t peak_block{};
    peak_block.peaks = peaks;
    wrapper->GetPeakInfo(&peak_block);
    check(peak_block.peaks_out == 1 && peaks[0] == 0.75 && native->peak_calls == 1,
          "source waveforms were not retained");
    wrapper->Peaks_Clear(true);
    check(wrapper->PeaksBuild_Begin() == 1 && wrapper->PeaksBuild_Run() == 2,
          "native peak building did not run");
    wrapper->PeaksBuild_Finish();
    check(native->clear_deleted_file && native->finish_calls == 1, "native peak lifecycle was incomplete");
    wrapper->SetAvailable(false);
    check(!wrapper->IsAvailable(), "offline state was lost");
    check(wrapper->SetFileName("relinked.mov") && std::strcmp(wrapper->GetFileName(), "relinked.mov") == 0,
          "relink did not reach the private source");
    check(wrapper->GetLength() == 7.75 && wrapper->GetLengthBeats() == 12 &&
          wrapper->GetBitsPerSample() == 24 && wrapper->GetPreferredPosition() == 10,
          "source time or metadata changed");
    check(wrapper->PropertiesWindow(nullptr) == 0, "native source editor was exposed");
}

void ownership_and_duplication() {
    const auto before = destroyed_sources;
    auto* native = new MockSource;
    std::unique_ptr<PCM_source> wrapper(wrap_video_source(native));
    std::unique_ptr<PCM_source> copy(wrapper->Duplicate());
    auto* copied_native = static_cast<MockSource*>(native_video_source(copy.get()));
    check(copied_native && copied_native != native && copied_native->state == native->state,
          "duplicate shared or lost source state");
    copied_native->state[0] = "STARTPOS 99";
    check(native->state[0] == "STARTPOS 1.25", "duplicate mutation changed the Sound original");
    copy.reset();
    check(destroyed_sources == before + 1, "duplicate native ownership leaked");
    std::unique_ptr<PCM_source> released(release_native_video_source(wrapper.release()));
    check(released.get() == native && destroyed_sources == before + 1,
          "returning to Sound destroyed the native source");
    check(native_video_source(native) == nullptr, "ordinary native source was mistaken for wrapper");
    check(release_native_video_source(native) == native, "ordinary source ownership changed");
    released.reset();
    check(destroyed_sources == before + 2, "released native source ownership leaked");
    check(wrap_video_source(nullptr) == nullptr && release_native_video_source(nullptr) == nullptr,
          "null ownership operation failed");
}

void nested_state_roundtrip() {
    auto* native = new MockSource;
    const auto original_state = native->state;
    std::unique_ptr<PCM_source> original(wrap_video_source(native));
    MemoryContext saved;
    original->SaveState(&saved);
    check(saved.lines.front() == "VERSION 1" && saved.lines[1] == "<SOURCE MOCK_SECTION",
          "native source type was not persisted");

    auto read = saved;
    read.lines.emplace_back(">"); // The surrounding SOURCE REAMIER_VIDEO terminator.
    read.lines.emplace_back("UNRELATED_ITEM_STATE");
    std::unique_ptr<PCM_source> restored(registered_factory->CreateFromType("REAMIER_VIDEO", 0));
    check(restored && restored->LoadState("<SOURCE REAMIER_VIDEO", &read) == 0,
          "native state could not be restored");
    const auto* restored_native = static_cast<MockSource*>(native_video_source(restored.get()));
    check(restored_native && restored_native->state == original_state &&
          restored_native->loaded_header == "<SOURCE MOCK_SECTION",
          "section/reverse/stream settings changed during load");
    check(read.next + 1 == read.lines.size(), "native load consumed unrelated project state");
    MemoryContext saved_again;
    restored->SaveState(&saved_again);
    check(saved_again.lines == saved.lines, "save/load changed the opaque native source chunk");

    MemoryContext incomplete;
    incomplete.lines = {"VERSION 1", "<SOURCE MOCK_SECTION", "STARTPOS 3", ">"};
    auto* previous_native = native_video_source(restored.get());
    check(restored->LoadState("<SOURCE REAMIER_VIDEO", &incomplete) < 0 &&
          native_video_source(restored.get()) == previous_native,
          "incomplete state replaced the last good native source");
    MemoryContext unknown;
    unknown.lines = {"VERSION 1", "<SOURCE UNKNOWN_DECODER", ">", ">", "<TAKEFX"};
    check(restored->LoadState("<SOURCE REAMIER_VIDEO", &unknown) < 0 &&
          native_video_source(restored.get()) == previous_native,
          "unknown decoder discarded the last good native source");
    check(unknown.next == unknown.lines.size() - 1,
          "failed decoder load did not resume at the outer Item field");
    MemoryContext nested_wrapper;
    nested_wrapper.lines = {"VERSION 1", "<SOURCE REAMIER_VIDEO", ">", ">"};
    check(restored->LoadState("<SOURCE REAMIER_VIDEO", &nested_wrapper) < 0,
          "recursive wrapper state was accepted");
    MemoryContext future;
    future.lines = {"VERSION 2", "<SOURCE MOCK_SECTION", "STARTPOS 3", ">", ">", "<ITEM"};
    check(restored->LoadState("<SOURCE REAMIER_VIDEO", &future) < 0,
          "unsupported state version was accepted");
    check(future.next == future.lines.size() - 1,
          "unsupported wrapper version consumed unrelated state or left its chunk unread");
}

void native_loader_cannot_consume_later_items() {
    auto* native = new MockSource("MOCK_READ_TO_EOF");
    const auto original_state = native->state;
    std::unique_ptr<PCM_source> original(wrap_video_source(native));
    MemoryContext read;
    original->SaveState(&read);
    read.lines.emplace_back(">"); // Wrapper terminator, outside the native SOURCE.
    const auto first_unrelated_line = read.lines.size();
    read.lines.emplace_back("<TAKEFX");
    read.lines.emplace_back("FXID {keep-this-effect}");
    read.lines.emplace_back(">");
    read.lines.emplace_back(">"); // Item terminator.
    read.lines.emplace_back("<ITEM");
    read.lines.emplace_back("GUID {keep-this-sibling}");
    read.lines.emplace_back(">");

    std::unique_ptr<PCM_source> restored(registered_factory->CreateFromType("REAMIER_VIDEO", 0));
    // Actual REAPER Undo/Redo dispatch has already tokenized the header and
    // passes just its first token, unlike a caller supplying the complete line.
    check(restored->LoadState("<SOURCE", &read) == 0,
          "EOF-oriented native source could not be loaded");
    const auto* restored_native = static_cast<MockSource*>(native_video_source(restored.get()));
    check(restored_native && restored_native->state == original_state &&
          restored_native->lines_after_source == 0,
          "native loader saw state outside its own SOURCE chunk");
    check(read.next == first_unrelated_line,
          "native source loader consumed Take FX or a sibling Item");
    char next[64];
    check(read.GetLine(next, sizeof(next)) == 0 && std::strcmp(next, "<TAKEFX") == 0,
          "outer project parser did not resume at the next Item field");
}

} // namespace

int main() {
    try {
        reaper_plugin_info_t info{};
        info.Register = register_host;
        info.GetFunc = get_host_function;
        check(!register_video_source(nullptr), "invalid host registration succeeded");
        check(register_video_source(&info) && register_video_source(&info) && registration_balance == 1,
              "source factory registration failed");
        check(registered_factory->CreateFromType("VIDEO", 0) == nullptr &&
              registered_factory->CreateFromFile("clip.mov", 0) == nullptr,
              "wrapper claimed native media imports");
        silence_and_video_isolation();
        ownership_and_duplication();
        nested_state_roundtrip();
        native_loader_cannot_consume_later_items();
        check(live_sources == 0, "native source ownership leaked");
        unregister_video_source(&info);
        unregister_video_source(&info);
        check(registration_balance == 0 && !registered_factory, "source factory registration leaked");
        std::cout << "video source invariants passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
