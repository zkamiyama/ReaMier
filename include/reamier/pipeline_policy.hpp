// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace reamier::pipeline {
// Preserve the full effect ID before hashing. Zero selects the fusion cache.
inline constexpr int cache_id(int id) noexcept {
    return id>0 ? id : 0;
}
inline constexpr bool show(bool current,int id,std::uint64_t elapsed_ms) noexcept {
    return current && id>0 && elapsed_ms>=100;
}
inline constexpr bool permit(bool stopped,bool quiet,bool free,bool healthy) noexcept {
    return stopped && quiet && free && healthy;
}
// The payload must hold at least the Vulkan v1 header. Bound in bytes before allocation.
inline constexpr bool reusable(bool identity,bool header,bool checksum,std::uint64_t bytes) noexcept {
    return identity && header && checksum && bytes>=32 && bytes<=16*1024*1024;
}
// A foreground request may have populated the same slot while the job ran.
inline constexpr bool publish(bool running,bool success,bool occupied) noexcept {
    return running && success && !occupied;
}
}
