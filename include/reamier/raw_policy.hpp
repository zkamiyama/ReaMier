// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace reamier::raw_policy {
inline constexpr bool retry(bool allowed,bool playing,bool current) noexcept {
    return allowed && !playing && current;
}
inline constexpr bool retain(bool budget,bool pressure) noexcept {
    return budget && !pressure;
}
// Moving sources need the exact source timestamp in the cache key.
inline constexpr bool exact_source(bool certified,bool still,bool timeKeyed,
                                   bool interactive,bool temporalOrMapped) noexcept {
    return certified && (still || (timeKeyed && (interactive || temporalOrMapped)));
}
// Bind a pinned RAW plane only as a complete, immutable input.
inline constexpr bool direct_input(bool interactive,bool ready,bool full,
                                   bool storage,bool writable) noexcept {
    return interactive && ready && full && storage && !writable;
}
inline constexpr bool reusable(bool certified,bool same_inputs,bool same_contract,
                               bool complete,bool live) noexcept {
    return certified && same_inputs && same_contract && complete && live;
}
inline constexpr bool stable(bool known,bool inputsStable,bool controlsStable,
                             bool timeStable) noexcept {
    return known && inputsStable && controlsStable && timeStable;
}
inline constexpr bool prefix(std::size_t index,std::size_t cut,bool full) noexcept {
    return full && index<cut;
}
inline constexpr bool admit(std::uint64_t used,std::uint64_t bytes,std::uint64_t limit) noexcept {
    return bytes!=0 && used<=limit && bytes<=limit-used;
}
// Test a half-open strip against the input rows affected by an edit.
// Compare distances rather than expanding the intervals past INT64_MAX.
inline constexpr bool covered(std::int64_t top,std::int64_t bottom,std::int64_t dirtyTop,
                              std::int64_t dirtyBottom,std::int64_t halo) noexcept {
    return top>=0 && bottom>top && dirtyTop>=0 && dirtyBottom>=dirtyTop && halo>=0 &&
        (dirtyTop==dirtyBottom || dirtyTop-bottom>=halo || top-dirtyBottom>=halo);
}
}
