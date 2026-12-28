#pragma once

#include <memory>
#include <string>
#include <vector>

namespace reamier::host {

struct RuntimeLibrary {
    std::string name;
    std::string path;
    unsigned version = 0;
    unsigned required_version = 0;
};

struct WindowsRuntimeDiagnostics {
    std::string ffmpeg_source;
    std::string ffmpeg_directory;
    std::string selection_reason;
    std::vector<RuntimeLibrary> ffmpeg_libraries;
};

// Construct before the first MLT call and destroy after RenderWorker/Renderer.
// The extension must link mlt-7.dll with /DELAYLOAD and delayimp.lib so dependency
// discovery can run before Windows tries to resolve the MLT import table.
// This does not change the host's default DLL search policy or working directory.
class WindowsRuntime {
public:
    explicit WindowsRuntime(std::string utf8_runtime_prefix,
                            std::vector<std::string> host_ffmpeg_directories = {});
    ~WindowsRuntime();
    WindowsRuntime(const WindowsRuntime&) = delete;
    WindowsRuntime& operator=(const WindowsRuntime&) = delete;

    // <extension DLL directory>/ReaMier/runtime, using its HINSTANCE rather
    // than the REAPER executable directory. Only available on Windows.
    static std::string bundled_root(void* extension_module_handle);

    // FFmpeg DLLs may be shared with the host only as a coherent, compatible
    // set. This describes the actual loaded modules, not the CLI tool search.
    WindowsRuntimeDiagnostics diagnostics() const;
    // Never resolve arbitrary modules: only the six owned, validated FFmpeg
    // handles selected during construction.
    void* ffmpeg_symbol(const char* library,const char* symbol) const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace reamier::host
