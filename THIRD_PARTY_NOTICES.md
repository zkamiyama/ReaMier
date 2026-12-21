# Third-party notices

ReaMier is GPL-3.0-or-later. Build inputs are pinned in `cmake/Slang.cmake`, `cmake/Dependencies.cmake`, `cmake/mlt-runtime/vcpkg.json`, and `tools/build_mlt_windows.ps1`.

| Component | Upstream | License / use |
| --- | --- | --- |
| REAPER SDK | https://github.com/justinfrankel/reaper-sdk | zlib-style license in `sdk/LICENSE`; extension and video API headers |
| WDL / SWELL | https://github.com/justinfrankel/WDL | Cockos zlib-style notices in the source headers; native SDK types and line parsing |
| CLAP | https://github.com/free-audio/clap | MIT; plugin API headers |
| nlohmann/json | https://github.com/nlohmann/json | MIT, Niels Lohmann; JSON parsing and serialization |
| Slang | https://github.com/shader-slang/slang/releases/tag/v2026.24.2 | Apache-2.0 WITH LLVM-exception. The build embeds SPIR-V and compiles the generated CPU code with the Slang C++ prelude. The compiler is a build tool. |
| MLT | https://github.com/mltframework/mlt | LGPL library; the Windows runtime enables core and avformat, with optional GPL modules disabled |
| FFmpeg | https://ffmpeg.org | The Windows recipe disables GPL, nonfree and version3 features and records the actual configuration; refer to the bundled FFmpeg notices |
| vcpkg dependencies | https://github.com/microsoft/vcpkg | Their individual copyright files are copied from the installed package metadata |

Installed packages include the available license texts under `licenses/` and `UserPlugins/ReaMier/runtime/licenses/`. The runtime and installer carry `DISTRIBUTION-SOURCES.md` with exact source links. The matching release offers the ReaMier source and a separate dependency-source asset for each platform at no additional charge. The Windows asset includes the consumed upstream archives, pinned vcpkg ports and patches, pinned MLT source, and rebuild instructions. The bound runtime manifest records revisions, build arguments and runtime hashes.

MLT and FFmpeg are dynamically linked. ABI-compatible modified builds may replace the private runtime libraries. ReaMier does not enforce a signature or content-hash restriction on MLT or FFmpeg libraries in the private runtime. On Windows, a coherent FFmpeg set already loaded by the host, or located in a known REAPER directory, can be shared after ABI-major, minimum-version, build-configuration and path validation. An incompatible same-name library already loaded in the process is rejected. MLT itself is loaded from the private runtime. Other support DLLs loaded from a different location must match the bundled file contents.

ReaMier uses the Vulkan loader on the host. The Linux CI runs software Vulkan tests with Mesa lavapipe. These packages do not include Mesa.

The `melt` executable is GPL even when MLT's optional GPL modules are disabled. The dependency recipe uses it only for a build diagnostic and moves it out of the distributed runtime. REAPER itself is proprietary, is not included, and must be obtained and used under its own terms.
