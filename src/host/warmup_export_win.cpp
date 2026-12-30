// SPDX-License-Identifier: GPL-3.0-or-later
#include "../render/gpu_compositor.hpp"
#include <cstdint>

// Called by the installer helper in its own process, without initializing
// the REAPER entry point or the media runtime. Match Win32 FARPROC's ABI.
extern "C" __declspec(dllexport) std::intptr_t __stdcall ReaMierWarmEffectCache() noexcept {
    return reamier::detail::warm_effect_cache() ? 0 : 1;
}
