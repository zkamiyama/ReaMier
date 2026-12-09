// SPDX-License-Identifier: Unlicense
// A real DLL with an intentionally older public FFmpeg version. It is loaded
// only by an isolated test process, never by REAPER or the installed package.
#include <libavutil/version.h>

extern "C" __declspec(dllexport) unsigned avutil_version() {
    return static_cast<unsigned>(LIBAVUTIL_VERSION_MAJOR) << 16;
}
