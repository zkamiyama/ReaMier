#pragma once

#include <string_view>
#include <system_error>

namespace reamier::host::media_log {

constexpr bool starts(std::string_view value,std::string_view prefix) noexcept {
    return value.substr(0,prefix.size())==prefix;
}

constexpr bool tool_exited(std::string_view line,std::string_view tool) noexcept {
    if(tool.empty() || !starts(line,tool)) return false;
    line.remove_prefix(tool.size());
    constexpr std::string_view marker=" exited ";
    if(!starts(line,marker)) return false;
    line.remove_prefix(marker.size());
    if(starts(line,"-")) line.remove_prefix(1);
    const auto digit=[](char c){ return c>='0' && c<='9'; };
    std::size_t n=0;
    while(n<line.size() && n<12 && digit(line[n])) ++n;
    return n>0 && starts(line.substr(n),": ");
}

// Treat normalizer output as an untrusted input to this small, one-way
// classifier. Only allowlisted phrases leave it; nothing from stdout/stderr,
// program paths or source paths can become log text.
constexpr std::string_view exit_reason(int code,bool stopping,bool source_exists,int status_error,
                                       std::string_view output,std::string_view ffmpeg,
                                       std::string_view ffprobe) noexcept {
    if(code==124) return stopping ? "shutdown-cancelled" : "process-timeout";
    if(!source_exists) {
        if(status_error==static_cast<int>(std::errc::no_such_file_or_directory)
#ifdef _WIN32
           || status_error==3 // ERROR_PATH_NOT_FOUND
#endif
           ) return "source-missing";
        return status_error ? "source-status-error" : "source-not-regular";
    }
    constexpr std::string_view prefix="Normalization failed: ";
    if(starts(output,prefix)) {
        output.remove_prefix(prefix.size());
        if(tool_exited(output,ffprobe)) return "ffprobe-failed";
        if(tool_exited(output,ffmpeg)) return "ffmpeg-failed";
        constexpr std::string_view missing="Executable not found: ";
        if(starts(output,missing)) {
            output.remove_prefix(missing.size());
            const auto first=output.substr(0,output.find_first_of("\r\n"));
            if(!ffprobe.empty() && first==ffprobe) return "ffprobe-unavailable";
            if(!ffmpeg.empty() && first==ffmpeg) return "ffmpeg-unavailable";
        }
    }
    return "normalizer-failed";
}

constexpr std::string_view exception_reason(bool validating,std::string_view value,
                                            std::string_view executable) noexcept {
    if(validating) return "manifest-validation-failed";
    constexpr std::string_view cannot_start="Cannot start ";
    if(starts(value,cannot_start) && value.substr(cannot_start.size())==executable) return "python-start-failed";
    return "process-launch-failed";
}

} // namespace reamier::host::media_log
