// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace reamier::original {
constexpr unsigned ahead_slots=6;
constexpr std::uint64_t ahead_max_bytes=192ULL<<20;
constexpr bool ahead_reserve(unsigned count,std::uint64_t used,std::uint64_t cost,std::uint64_t cap) noexcept {
    return count<ahead_slots && cost>0 && used<=cap && cost<=cap-used;
}
constexpr bool ahead_deliver(bool current,bool exact,bool ready,bool stopped) noexcept {
    return current && exact && ready && !stopped;
}
}
namespace reamier::original {
constexpr bool packed_preview(bool playback,bool isolated,bool neutral,bool sized,bool opaque) noexcept {
    return playback && isolated && neutral && sized && opaque;
}
}
