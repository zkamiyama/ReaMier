// SPDX-License-Identifier: Unlicense
#pragma once

class PCM_source;
struct reaper_plugin_info_t;

namespace reamier::host {

// Main-thread registration. Sources keep the host's native factory for LoadState.
bool register_video_source(reaper_plugin_info_t* info);
void unregister_video_source(reaper_plugin_info_t* info);

// Takes ownership. Wrapping an existing ReaMier wrapper is a no-op.
PCM_source* wrap_video_source(PCM_source* owned_native);

// Borrowed pointer; null for a source that is not a ReaMier wrapper.
PCM_source* native_video_source(PCM_source* source) noexcept;

// Consumes a ReaMier wrapper and returns ownership of the original native source.
// A non-wrapper is returned unchanged, retaining the caller's ownership.
PCM_source* release_native_video_source(PCM_source* source);

} // namespace reamier::host
