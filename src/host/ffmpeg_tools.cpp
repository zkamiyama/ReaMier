#include "ffmpeg_tools.hpp"
#include "command_log.hpp"

#include <filesystem>
#include <cstdio>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace reamier::host {
namespace {
namespace fs = std::filesystem;
using command_log::Level;
template<class... Args>
void tool_event(Level level,std::string_view event,const char* format,Args... args) noexcept {
    char text[176]{};
    std::snprintf(text,sizeof(text),format,args...);
    command_log::emit(level,"runtime",event,text);
}
#ifdef _WIN32
constexpr const char* executable_suffix = ".exe";
constexpr char path_separator = ';';
#else
constexpr const char* executable_suffix = "";
constexpr char path_separator = ':';
#endif

std::string absolute_path(const fs::path& path) {
    return fs::absolute(path).lexically_normal().u8string();
}

bool file_exists(const std::string& path) {
    std::error_code error;
    return !path.empty() && fs::is_regular_file(fs::u8path(path), error) && !error;
}

std::string resolve_override(const std::string& value, const std::vector<std::string>& directories) {
    if (value.empty() || value.find('\0') != std::string::npos)
        throw std::runtime_error("An explicit FFmpeg/ffprobe override is empty or invalid");
    const auto input = fs::u8path(value);
    if (input.is_absolute() || input.has_parent_path()) return absolute_path(input);
    for (const auto& directory : directories) {
        const auto candidate = fs::u8path(directory) / input;
        if (file_exists(candidate.u8string())) return absolute_path(candidate);
#ifdef _WIN32
        if (!input.has_extension() && file_exists(candidate.u8string() + executable_suffix))
            return absolute_path(fs::u8path(candidate.u8string() + executable_suffix));
#endif
    }
    throw std::runtime_error("Explicit executable is not on PATH: " + value);
}

struct VersionInfo {
    std::string version;
    std::string first_line;
    std::map<std::string, std::string> libraries;
};

VersionInfo read_version(const std::string& executable, const std::string& program,
                         const FfmpegToolSearch& search, const ToolVersionRunner& runner) {
    const auto result = runner({executable, "-version"}, search.version_timeout);
    if (result.exit_code != 0)
        throw std::runtime_error(program + " -version failed with exit code " + std::to_string(result.exit_code));
    VersionInfo info;
    const std::string prefix = program + " version ";
    const std::regex library(R"(^\s*(libavutil|libavcodec|libavformat)\s+\d+\.\s*\d+\.\s*\d+\s*/\s*(\d+)\.\s*(\d+)\.\s*(\d+))");
    std::istringstream lines(result.output);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, prefix.size(), prefix) == 0) {
            std::istringstream version(line.substr(prefix.size()));
            version >> info.version;
            info.first_line = line;
        }
        std::smatch match;
        if (std::regex_search(line, match, library))
            info.libraries[match[1].str()] = match[2].str() + "." + match[3].str() + "." + match[4].str();
    }
    if (info.version.empty() || info.libraries.size() != 3)
        throw std::runtime_error(program + " did not report a valid version and runtime library versions");
    return info;
}
} // namespace

std::vector<std::string> split_executable_path(const std::string& path) {
    std::vector<std::string> result;
    std::istringstream fields(path);
    std::string field;
    while (std::getline(fields, field, path_separator)) {
        if (field.size() >= 2 && field.front() == '"' && field.back() == '"') field = field.substr(1, field.size() - 2);
        if (!field.empty()) result.push_back(field);
    }
    return result;
}

FfmpegTools discover_ffmpeg_tools(const FfmpegToolSearch& search, ToolVersionRunner runner) {
    if (!runner) runner = [](const auto& args, auto timeout) { return run_process(args, timeout); };
    FfmpegTools result;
    tool_event(Level::info,"tool-discovery-start","explicit=%d bundled-configured=%d path-candidates=%zu",
        int(bool(search.ffmpeg_override)||bool(search.ffprobe_override)),int(!search.bundled_bin.empty()),search.path_directories.size());
    auto try_pair = [&](const std::string& source, const std::string& ffmpeg, const std::string& ffprobe) {
        FfmpegToolAttempt attempt{source, ffmpeg, ffprobe, {}};
        const char* failure="cli-pair-missing";
        try {
            if (!file_exists(ffmpeg) || !file_exists(ffprobe))
                throw std::runtime_error("Both ffmpeg and ffprobe executables are required; codec libraries alone are insufficient");
            failure="ffmpeg-version-check-failed";
            const auto encoder = read_version(ffmpeg, "ffmpeg", search, runner);
            failure="ffprobe-version-check-failed";
            const auto probe = read_version(ffprobe, "ffprobe", search, runner);
            failure="ffmpeg-version-unsupported";
            const int format_major=std::stoi(encoder.libraries.at("libavformat"));
            if (format_major < 60 || std::stoi(probe.libraries.at("libavformat")) < 60)
                throw std::runtime_error("Video preparation requires FFmpeg 6 or newer (libavformat runtime major >= 60)");
            failure="encoder-probe-version-mismatch";
            if (encoder.version != probe.version || encoder.libraries != probe.libraries)
                throw std::runtime_error("FFmpeg and ffprobe executable/runtime versions do not match");
            result.available = true;
            result.source = source;
            result.ffmpeg = ffmpeg;
            result.ffprobe = ffprobe;
            result.version = encoder.version;
            result.ffmpeg_version = encoder.first_line;
            result.ffprobe_version = probe.first_line;
            tool_event(Level::info,"video-tools-ready","source=%s libavformat-major=%d attempts=%zu",
                       source.c_str(),format_major,result.attempts.size()+1);
        } catch (const std::exception& error) {
            attempt.error = error.what();
            // Missing ordinary PATH directories are common, so log only the
            // aggregate unless a real candidate or an explicit override failed.
            if(std::string_view(failure)!="cli-pair-missing" || source=="explicit override")
                tool_event(source=="explicit override"?Level::warning:Level::trace,"video-tool-pair-rejected",
                           "source=%s reason=%s",source.c_str(),failure);
        }
        result.attempts.push_back(std::move(attempt));
        return result.available;
    };
    try {
        if (search.ffmpeg_override || search.ffprobe_override) {
            std::string ffmpeg, ffprobe;
            if (search.ffmpeg_override) ffmpeg = resolve_override(*search.ffmpeg_override, search.path_directories);
            if (search.ffprobe_override) ffprobe = resolve_override(*search.ffprobe_override, search.path_directories);
            if (ffmpeg.empty()) ffmpeg = absolute_path(fs::u8path(ffprobe).parent_path() / (std::string("ffmpeg") + executable_suffix));
            if (ffprobe.empty()) ffprobe = absolute_path(fs::u8path(ffmpeg).parent_path() / (std::string("ffprobe") + executable_suffix));
            if (!try_pair("explicit override", ffmpeg, ffprobe))
                result.error = "Explicit FFmpeg tool selection is invalid: " + result.attempts.back().error
                    + ". Set REAMIER_FFMPEG and REAMIER_FFPROBE to a matching executable pair, then restart REAPER.";
            if(!result.available) tool_event(Level::error,"video-tools-unavailable","explicit-pair-rejected");
            return result;
        }
        std::set<std::string> visited;
        auto directory = [&](const std::string& path, const std::string& source) {
            if (path.empty()) return false;
            const auto root = absolute_path(fs::u8path(path));
            if (!visited.insert(root).second) return false;
            return try_pair(source, absolute_path(fs::u8path(root) / (std::string("ffmpeg") + executable_suffix)),
                            absolute_path(fs::u8path(root) / (std::string("ffprobe") + executable_suffix)));
        };
        for (const auto& path : search.reaper_directories)
            if (directory(path, "REAPER directory CLI")) return result;
        if (directory(search.bundled_bin, "bundled runtime CLI")) return result;
        for (const auto& path : search.path_directories)
            if (directory(path, "PATH CLI")) return result;
        result.error = "No matching FFmpeg/ffprobe executable pair is available. Install both command-line tools or set "
            "REAMIER_FFMPEG and REAMIER_FFPROBE, then restart REAPER. REAPER's codec libraries are not command-line tools; "
            "the public REAPER SDK does not provide an independent time-addressable video decoder fallback.";
        tool_event(Level::error,"video-tools-unavailable","no-matching-pair attempts=%zu",result.attempts.size());
    } catch (const std::exception& error) {
        result.error = "FFmpeg tool discovery failed: " + std::string(error.what());
        if (search.ffmpeg_override || search.ffprobe_override)
            result.error += ". The explicit override was not replaced by another installation.";
        tool_event(Level::error,"video-tools-unavailable","%s",
            (search.ffmpeg_override||search.ffprobe_override)?"explicit-selection-could-not-resolve":"discovery-failed");
    }
    return result;
}
} // namespace reamier::host
