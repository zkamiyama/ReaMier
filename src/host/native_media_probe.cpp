#include "native_media_probe.hpp"
#include "command_log.hpp"
#include "reaper_plugin.h"
#include "../WDL/lice/lice.h"

#include <array>
#include <cmath>
#include <exception>
#include <cstdio>
#include <memory>

namespace reamier::host {
namespace {
using command_log::Level;
void native_failure(const char* reason) noexcept {
    command_log::emit(Level::warning,"native-media","inspection-unavailable",reason);
}
}
NativeMediaProbe::NativeMediaProbe(NativeMediaApi api) : api_(api), owner_thread_(std::this_thread::get_id()) {}
bool NativeMediaProbe::available() const noexcept { return api_.create_from_file && api_.destroy_source; }

NativeMediaInfo NativeMediaProbe::inspect(const std::string& filename) const {
    NativeMediaInfo result;
    if (std::this_thread::get_id() != owner_thread_) {
        result.error = "Native media inspection must run on REAPER's main thread";
        native_failure("not-main-thread");
        return result;
    }
    if (!available()) { result.error = "REAPER source-inspection APIs are unavailable"; native_failure("api-unavailable"); return result; }
    if (filename.empty() || filename.find('\0') != std::string::npos) {
        result.error = "A valid media filename is required";
        native_failure("invalid-input");
        return result;
    }
    try {
        std::unique_ptr<PCM_source, void (*)(PCM_source*)> source(api_.create_from_file(filename.c_str()), api_.destroy_source);
        if (!source) { result.error = "REAPER could not create a source for this file"; native_failure("source-open-failed"); return result; }
        result.source_created = true;
        result.available = source->IsAvailable();
        if (const auto* type = source->GetType()) result.source_type = type;
        const auto length = source->GetLength();
        if (std::isfinite(length) && length >= 0) result.length_seconds = length;
        result.has_audio = source->GetNumChannels() > 0 && source->GetSampleRate() > 0
            && source->Extended(PCM_SOURCE_EXT_NOAUDIO, nullptr, nullptr, nullptr) == 0;
        std::array<char, 16384> info{};
        if (source->Extended(PCM_SOURCE_EXT_GETINFOSTRING, info.data(),
                             reinterpret_cast<void*>(static_cast<INT_PTR>(info.size())), nullptr)) {
            info.back() = '\0';
            result.information = info.data();
        }
        LICE_IBitmap* image = nullptr;
        if (source->Extended(PCM_SOURCE_EXT_GETIMAGE, &image, nullptr, nullptr) && image) {
            result.image_width = image->getWidth();
            result.image_height = image->getHeight();
            result.source_image_available = result.image_width > 0 && result.image_height > 0;
        }
        if (!result.available) {
            result.error = "REAPER created an offline or unavailable media source";
            native_failure("source-offline");
        } else {
            char detail[128]{};
            // A native source image is not evidence of time-addressable video.
            std::snprintf(detail,sizeof(detail),"audio=%d source-image=%d dimensions=%dx%d",
                          int(result.has_audio),int(result.source_image_available),result.image_width,result.image_height);
            command_log::emit(Level::trace,"native-media","source-inspected",detail);
        }
    } catch (const std::exception& error) {
        result.error = error.what();
        native_failure("source-inspection-failed");
    }
    return result;
}
} // namespace reamier::host
