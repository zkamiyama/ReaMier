// SPDX-License-Identifier: Unlicense
#include "../../src/host/native_media_probe.hpp"
#include "reaper_plugin.h"
#include "../WDL/lice/lice.h"

#include <cstdio>
#include <cstring>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace reamier::host;
namespace {
int checks = 0, created = 0, destroyed = 0, samples_requested = 0;
void require(bool value, const char* message) { ++checks; if (!value) throw std::runtime_error(message); }
class Bitmap : public LICE_IBitmap {
public:
    LICE_pixel* getBits() override { return nullptr; }
    int getWidth() override { return 16; }
    int getHeight() override { return 8; }
    int getRowSpan() override { return 16; }
    bool resize(int, int) override { throw std::runtime_error("Probe must not resize a source-owned image"); }
};
class Source : public PCM_source {
public:
    explicit Source(std::string path) : path_(std::move(path)) { ++created; }
    ~Source() override { ++destroyed; }
    PCM_source* Duplicate() override { return nullptr; }
    bool IsAvailable() override { return path_ != "offline"; }
    const char* GetType() override { return "VIDEO"; }
    const char* GetFileName() override { return path_.c_str(); }
    bool SetFileName(const char*) override { return false; }
    int GetNumChannels() override { return 2; }
    double GetSampleRate() override { return 48000; }
    double GetLength() override { return 2; }
    int PropertiesWindow(HWND) override { return 0; }
    void GetSamples(PCM_source_transfer_t*) override { ++samples_requested; }
    void GetPeakInfo(PCM_source_peaktransfer_t*) override {}
    void SaveState(ProjectStateContext*) override {}
    int LoadState(const char*, ProjectStateContext*) override { return -1; }
    void Peaks_Clear(bool) override {}
    int PeaksBuild_Begin() override { return 0; }
    int PeaksBuild_Run() override { return 0; }
    void PeaksBuild_Finish() override {}
    int Extended(int call, void* first, void* second, void*) override {
        if (call == PCM_SOURCE_EXT_GETINFOSTRING) {
            std::snprintf(static_cast<char*>(first), static_cast<std::size_t>(reinterpret_cast<INT_PTR>(second)),
                          "%s", "Using a host-selected decoder\nLoaded from a host-owned path");
            return 1;
        }
        if (call == PCM_SOURCE_EXT_NOAUDIO) return path_ == "still.png";
        if (call == PCM_SOURCE_EXT_GETIMAGE && path_ == "still.png") {
            *static_cast<LICE_IBitmap**>(first) = &image_;
            return 1;
        }
        return 0;
    }
private:
    std::string path_;
    Bitmap image_;
};
PCM_source* create(const char* path) { return std::strcmp(path, "missing") ? new Source(path) : nullptr; }
void destroy(PCM_source* source) { delete source; }
}
int main() {
    try {
        NativeMediaProbe probe({create, destroy});
        require(probe.available(), "source-inspection functions should be available");
        const auto video = probe.inspect("clip.mkv");
        require(video.source_created && video.available && video.has_audio, "source metadata missing");
        require(video.source_type == "VIDEO" && video.length_seconds == 2 && !video.information.empty(), "native information not copied");
        require(!video.arbitrary_time_video_decode && !video.source_image_available, "inspection must not imply a video decoder");
        const auto still = probe.inspect("still.png");
        require(still.source_image_available && still.image_width == 16 && still.image_height == 8 && !still.has_audio, "source image metadata missing");
        require(!still.arbitrary_time_video_decode, "GETIMAGE must not be advertised as time-addressable video");
        require(created == destroyed && samples_requested == 0, "probe must release its own sources without rendering audio");
        const auto offline = probe.inspect("offline");
        require(offline.source_created && !offline.available && !offline.error.empty(), "offline source must be reported");
        require(!probe.inspect("missing").source_created, "null source must be handled");
        require(!probe.inspect("").error.empty(), "empty path must be rejected");
        require(!probe.inspect(std::string("bad\0path", 8)).error.empty(), "embedded NUL must be rejected");
        const auto before = created;
        const auto wrong_thread = std::async(std::launch::async, [&] { return probe.inspect("clip.mkv"); }).get();
        require(!wrong_thread.error.empty() && created == before, "foreign thread must not call REAPER");
        require(created == destroyed, "all independent sources must be destroyed");
        NativeMediaProbe unavailable({});
        require(!unavailable.available() && !unavailable.inspect("clip.mkv").error.empty(), "unavailable APIs must be reported");
        std::cout << "Native source-inspection checks passed: " << checks << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
