// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
namespace reamier::original {
inline constexpr std::size_t maximum_cursors=8;
inline constexpr std::size_t maximum_cursors_per_stream=2;
// Existing foreground Reader seeks once a forward jump exceeds two seconds.
// This is only a cursor placement hint; it does not select or certify pixels.
inline constexpr double distant_seconds=2.;
constexpr bool cursor_room(std::size_t resident,std::uint64_t used,
                           std::uint64_t added,std::uint64_t limit) noexcept {
    return resident<maximum_cursors && used<=limit && added<=limit-used;
}
constexpr bool distant_spare(bool enabled,std::size_t stream_cursors,double distance,bool room) noexcept {
    return enabled && stream_cursors==1 && distance>=distant_seconds && room;
}
}
