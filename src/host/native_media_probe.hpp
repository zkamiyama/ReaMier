#pragma once
// SPDX-License-Identifier: Unlicense

#include <string>
#include <thread>

class PCM_source;

namespace reamier::host {
struct NativeMediaApi {
    PCM_source* (*create_from_file)(const char*) = nullptr;
    void (*destroy_source)(PCM_source*) = nullptr;
};

struct NativeMediaInfo {
    bool source_created = false;
    bool available = false;
    bool has_audio = false;
    bool source_image_available = false;
    bool arbitrary_time_video_decode = false;
    int image_width = 0;
    int image_height = 0;
    double length_seconds = 0;
    std::string source_type;
    std::string information;
    std::string error;
};

// Construct and call on REAPER's main thread. The probe creates an independent
// PCM_source and destroys only that source; it never changes project objects.
// GETIMAGE is an image/cover/thumbnail accessor without a time argument. Its
// presence is deliberately not advertised as a general video decoder.
class NativeMediaProbe {
public:
    explicit NativeMediaProbe(NativeMediaApi api);
    bool available() const noexcept;
    NativeMediaInfo inspect(const std::string& filename) const;
private:
    NativeMediaApi api_;
    std::thread::id owner_thread_;
};
} // namespace reamier::host
