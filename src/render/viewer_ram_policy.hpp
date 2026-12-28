// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>

namespace reamier::detail::viewer_ram {
constexpr unsigned slots=8;
constexpr std::uint64_t max_frame=32ULL<<20;
constexpr std::uint64_t max_pool=64ULL<<20;
constexpr std::uint64_t pool_limit(std::uint64_t requested) noexcept {
    return std::min(max_pool,requested/8);
}
constexpr bool admit(std::uint64_t spent,std::uint64_t bytes,std::uint64_t budget,std::uint64_t frame_max,
                     unsigned live,unsigned max_slots,bool accepted,bool playing,bool pending) noexcept {
    return accepted && !playing && !pending && live<max_slots && bytes && bytes<=frame_max &&
        spent<=budget && bytes<=budget-spent;
}
constexpr bool retire_source(bool submitted,bool source_matches) noexcept {return submitted && source_matches;}
constexpr bool publish(bool same_scope,bool signaled,bool retained) noexcept {
    return same_scope && signaled && retained;
}
}
