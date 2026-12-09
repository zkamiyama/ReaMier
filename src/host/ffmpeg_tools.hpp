#pragma once
// SPDX-License-Identifier: Unlicense

#include "process.hpp"

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace reamier::host {

struct FfmpegToolSearch {
    std::optional<std::string> ffmpeg_override;
    std::optional<std::string> ffprobe_override;
    std::vector<std::string> reaper_directories;
    std::string bundled_bin;
    std::vector<std::string> path_directories;
    std::chrono::seconds version_timeout{3};
};

struct FfmpegToolAttempt {
    std::string source;
    std::string ffmpeg;
    std::string ffprobe;
    std::string error;
};

struct FfmpegTools {
    bool available = false;
    std::string source;
    std::string ffmpeg;
    std::string ffprobe;
    std::string version;
    std::string ffmpeg_version;
    std::string ffprobe_version;
    std::string error;
    std::vector<FfmpegToolAttempt> attempts;
};

using ToolVersionRunner = std::function<ProcessResult(const std::vector<std::string>&, std::chrono::seconds)>;

// Explicit overrides are authoritative: a bad/mismatched pair never falls
// through. Otherwise try REAPER directories, bundled executables, then PATH.
// A REAPER-directory CLI pair does not imply that REAPER loaded its libraries.
// This executes separate CLI processes and never loads a codec DLL in the host.
// Minimum supported normalization tools: libavformat runtime major >= 60 (FFmpeg 6).
FfmpegTools discover_ffmpeg_tools(const FfmpegToolSearch& search, ToolVersionRunner runner = {});
std::vector<std::string> split_executable_path(const std::string& path);

} // namespace reamier::host
