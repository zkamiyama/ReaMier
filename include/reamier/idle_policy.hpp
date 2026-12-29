// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace reamier::idle_policy {
constexpr bool admit(bool stopped,bool quiet,bool foreground_free,bool cpu,
                     bool gpu,bool budget,bool in_range) noexcept {
    return stopped && quiet && foreground_free && cpu && gpu && budget && in_range;
}
constexpr bool publish(bool current,bool unchanged,bool complete,bool budget,
                       bool uninterrupted) noexcept {
    return current && unchanged && complete && budget && uninterrupted;
}
constexpr bool hit(bool exact_time,bool same_display,bool complete,bool current) noexcept {
    return exact_time && same_display && complete && current;
}
// Visit a single half-open range once, starting at the cursor if inside.
// Check the unsigned offset before narrowing it, then add only bounded
// distances. Invalid ranges and a completed pass both return -1.
constexpr std::int64_t target(std::int64_t first,std::int64_t after,
                              std::int64_t cursor,std::uint64_t offset) noexcept {
    if(first<0 || after<=first || offset>=std::uint64_t(after-first))return -1;
    const auto start=first<=cursor && cursor<after ? cursor : first;
    const auto right=after-start;
    const auto i=std::int64_t(offset);
    return i<right ? start+i : first+(i-right);
}
constexpr bool untouched(std::int64_t first,std::int64_t after,
                         std::int64_t dirty_first,std::int64_t dirty_after) noexcept {
    return first>=0 && first<after && dirty_first>=0 && dirty_first<dirty_after &&
           (after<=dirty_first || dirty_after<=first);
}
}
