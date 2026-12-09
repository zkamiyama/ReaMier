// SPDX-License-Identifier: Unlicense
#include "../../src/host/ffmpeg_tools.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

using namespace reamier::host;
namespace fs = std::filesystem;
namespace {
int checks = 0;
void require(bool condition, const char* message) { ++checks; if (!condition) throw std::runtime_error(message); }
#ifdef _WIN32
const std::string suffix = ".exe";
#else
const std::string suffix;
#endif
std::string version(const std::string& program, const std::string& release = "7.1.6", int codec = 61, int format = 61) {
    return program + " version " + release + " Copyright FFmpeg\n"
        "libavutil      59. 39.100 / 59. 39.100\nlibavcodec     " + std::to_string(codec)
        + ". 19.100 / " + std::to_string(codec) + ". 19.100\nlibavformat    " + std::to_string(format)
        + ".  7.100 / " + std::to_string(format) + ".  7.100\n";
}
void touch(const fs::path& path) { fs::create_directories(path.parent_path()); std::ofstream(path).put('x'); }
void pair(const fs::path& directory) { touch(directory / ("ffmpeg" + suffix)); touch(directory / ("ffprobe" + suffix)); }
}

int main() {
    const auto root = fs::temp_directory_path() / ("reamier-tools-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        const auto reaper = root / "REAPER with spaces";
        const auto bundled = root / "runtime" / "bin";
        const auto system = root / "system";
        pair(reaper); pair(bundled); pair(system);
        FfmpegToolSearch search;
        search.reaper_directories = {reaper.u8string()};
        search.bundled_bin = bundled.u8string();
        search.path_directories = {system.u8string()};
        std::vector<std::string> calls;
        std::map<std::string, ProcessResult> overrides;
        auto runner = [&](const std::vector<std::string>& args, std::chrono::seconds timeout) {
            require(args.size() == 2 && args[1] == "-version", "version probing must use an argument vector");
            require(timeout == std::chrono::seconds(3), "version probe must remain bounded");
            calls.push_back(args[0]);
            if (const auto found = overrides.find(args[0]); found != overrides.end()) return found->second;
            return ProcessResult{0, version(fs::u8path(args[0]).stem().u8string())};
        };
        auto found = discover_ffmpeg_tools(search, runner);
        require(found.available && found.source == "REAPER directory CLI", "REAPER directory must precede bundled/PATH tools");
        require(found.ffmpeg == (reaper / ("ffmpeg" + suffix)).u8string() && calls.size() == 2, "selected tools must be exact executable paths");
        search.ffmpeg_override = (bundled / ("ffmpeg" + suffix)).u8string();
        calls.clear(); found = discover_ffmpeg_tools(search, runner);
        require(found.available && found.source == "explicit override" && found.ffprobe == (bundled / ("ffprobe" + suffix)).u8string(),
                "one explicit override must select its sibling companion");
        search.ffmpeg_override = (root / ("missing" + suffix)).u8string();
        calls.clear(); found = discover_ffmpeg_tools(search, runner);
        require(!found.available && calls.empty() && found.error.find("Explicit") != std::string::npos,
                "invalid explicit override must never fall back");
        search.ffmpeg_override = "";
        found = discover_ffmpeg_tools(search, runner);
        require(!found.available && found.error.find("explicit override was not replaced") != std::string::npos,
                "empty explicit override must remain authoritative");
        search.ffmpeg_override.reset();
        const auto reaper_encoder = (reaper / ("ffmpeg" + suffix)).u8string();
        const auto reaper_probe = (reaper / ("ffprobe" + suffix)).u8string();
        overrides[reaper_encoder] = {0, version("ffmpeg", "4.4", 58, 58)};
        overrides[reaper_probe] = {0, version("ffprobe", "4.4", 58, 58)};
        found = discover_ffmpeg_tools(search, runner);
        require(found.available && found.source == "bundled runtime CLI" && found.attempts[0].error.find("FFmpeg 6") != std::string::npos,
                "an old REAPER-directory CLI must yield to supported bundled tools");
        search.ffmpeg_override = reaper_encoder;
        found = discover_ffmpeg_tools(search, runner);
        require(!found.available && found.error.find("FFmpeg 6") != std::string::npos,
                "explicit unsupported CLI must fail without switching installations");
        overrides[reaper_encoder] = {0, version("ffmpeg", "N-123456-git", 60, 60)};
        overrides[reaper_probe] = {0, version("ffprobe", "N-123456-git", 60, 60)};
        found = discover_ffmpeg_tools(search, runner);
        require(found.available, "numeric runtime library version must support git-version CLI strings");
        search.ffmpeg_override.reset(); overrides.clear();
        overrides[reaper_probe] = {0, version("ffprobe", "6.1.1")};
        found = discover_ffmpeg_tools(search, runner);
        require(found.available && found.source == "bundled runtime CLI" && !found.attempts[0].error.empty(),
                "mismatched automatic candidate must be diagnosed before using a valid pair");
        overrides[reaper_probe] = {0, version("ffprobe", "7.1.6", 60)};
        search.ffmpeg_override = (reaper / ("ffmpeg" + suffix)).u8string();
        found = discover_ffmpeg_tools(search, runner);
        require(!found.available && found.error.find("versions do not match") != std::string::npos,
                "same CLI release with mismatched runtime libraries must fail");
        overrides[reaper_probe] = {124, "timeout"};
        found = discover_ffmpeg_tools(search, runner);
        require(!found.available && found.error.find("124") != std::string::npos, "timed-out explicit pair must not fall back");
        overrides[reaper_probe] = {0, version("ffmpeg")};
        found = discover_ffmpeg_tools(search, runner);
        require(!found.available, "ffprobe must identify itself as ffprobe");
        overrides.clear(); search.ffmpeg_override.reset();
        fs::remove(reaper / ("ffmpeg" + suffix)); fs::remove(reaper / ("ffprobe" + suffix));
        touch(reaper / "avcodec-61.dll"); touch(reaper / "avformat-61.dll");
        search.bundled_bin.clear();
        calls.clear(); found = discover_ffmpeg_tools(search, runner);
        require(found.available && found.source == "PATH CLI" && calls.size() == 2, "codec DLLs alone are not CLI tools");
        const auto first = root / "incomplete1", second = root / "incomplete2";
        touch(first / ("ffmpeg" + suffix)); touch(second / ("ffprobe" + suffix));
        search.path_directories = {first.u8string(), second.u8string()};
        calls.clear(); found = discover_ffmpeg_tools(search, runner);
        require(!found.available && calls.empty(), "PATH must not combine executables from unrelated directories");
        search.path_directories.push_back(system.u8string());
        search.ffmpeg_override = "ffmpeg" + suffix;
        search.ffprobe_override = (system / ("ffprobe" + suffix)).u8string();
        found = discover_ffmpeg_tools(search, runner);
        require(found.available && found.source == "explicit override", "explicit matching versions may be in separately selected directories");
        search.ffmpeg_override = std::string("bad\0path", 8);
        found = discover_ffmpeg_tools(search, runner);
        require(!found.available, "NUL in override must be rejected");
        fs::remove_all(root);
        std::cout << "FFmpeg executable discovery checks passed: " << checks << '\n';
        return 0;
    } catch (const std::exception& error) {
        fs::remove_all(root);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
