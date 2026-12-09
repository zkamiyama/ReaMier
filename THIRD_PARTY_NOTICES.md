# Third-party notices

ReaMier's own source is distributed under the Unlicense. That dedication does not change any third-party license. Build inputs are pinned in `cmake/Dependencies.cmake`, `cmake/mlt-runtime/vcpkg.json`, and `tools/build_mlt_windows.ps1`.

| Component | Upstream | License / use |
| --- | --- | --- |
| REAPER SDK | https://github.com/justinfrankel/reaper-sdk | zlib-style license in `sdk/LICENSE`; extension and video API headers |
| WDL / SWELL | https://github.com/justinfrankel/WDL | Cockos zlib-style notices in the source headers; native SDK types and line parsing |
| CLAP | https://github.com/free-audio/clap | MIT; plugin API headers |
| nlohmann/json | https://github.com/nlohmann/json | MIT, Niels Lohmann; JSON parsing and serialization |
| MLT | https://github.com/mltframework/mlt | LGPL library; the Windows runtime enables core and avformat, with optional GPL modules disabled |
| FFmpeg | https://ffmpeg.org | The Windows recipe disables GPL, nonfree and version3 features and records the actual configuration; refer to the bundled FFmpeg notices |
| vcpkg dependencies | https://github.com/microsoft/vcpkg | Their individual copyright files are copied from the installed package metadata |

Installed packages include the available license texts under `licenses/` and `UserPlugins/ReaMier/runtime/licenses/`. The Windows package also includes `DependencySources/`: the consumed upstream source archives, the pinned vcpkg ports and patches, the pinned MLT source, and rebuilding instructions. Its dependency manifest records revisions, build arguments and runtime hashes.

MLT and FFmpeg are dynamically linked. ABI-compatible modified builds may replace the private runtime libraries. ReaMier does not enforce a signature or content-hash restriction on those libraries. A foreign DLL with the same name already loaded in REAPER is rejected to avoid binding to an incompatible build.

The `melt` executable is GPL even when MLT's optional GPL modules are disabled. The dependency recipe uses it only for a build diagnostic and moves it out of the distributed runtime. REAPER itself is proprietary, is not included, and must be obtained and used under its own terms.
