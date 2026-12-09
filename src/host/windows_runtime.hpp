#pragma once
// SPDX-License-Identifier: Unlicense

#include <memory>
#include <string>

namespace reamier::host {

// Construct before the first MLT call and destroy after RenderWorker/Renderer.
// The extension must link mlt-7.dll with /DELAYLOAD and delayimp.lib so dependency
// discovery can run before Windows tries to resolve the MLT import table.
// This does not change the host's default DLL search policy or working directory.
class WindowsRuntime {
public:
    explicit WindowsRuntime(std::string utf8_runtime_prefix);
    ~WindowsRuntime();
    WindowsRuntime(const WindowsRuntime&) = delete;
    WindowsRuntime& operator=(const WindowsRuntime&) = delete;

    // <extension DLL directory>/ReaMier/runtime, using its HINSTANCE rather
    // than the REAPER executable directory. Only available on Windows.
    static std::string bundled_root(void* extension_module_handle);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace reamier::host
