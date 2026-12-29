// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace reamier::transport_policy {
// Time is monotonic. Compare ages instead of adding a deadline near UINT64_MAX.
constexpr bool live(bool current,bool playing,bool unchanged,std::uint64_t now,
                    std::uint64_t sampled,std::uint64_t horizon) noexcept {
    return current && playing && unchanged && sampled<=now && now-sampled<horizon;
}

// The transport flag can precede the first change in the audio clock.
constexpr bool can_issue(bool moving,std::uint64_t sequence) noexcept {
    return sequence>=1 && (sequence==1 || moving);
}

// Keep all time inside [first,after), including a mid-loop start. Both
// residues are below INT64_MAX, so their unsigned sum cannot overflow.
constexpr std::int64_t advance(std::int64_t first,std::int64_t after,
                               std::int64_t frame,std::uint64_t steps) noexcept {
    if(first<0 || frame<first || frame>=after)return -1;
    const auto count=std::uint64_t(after-first);
    const auto offset=std::uint64_t(frame-first)+steps%count;
    return first+std::int64_t(offset%count);
}

// A successful API handoff may be observed on the UI after an epoch change.
// Physical scanout and UI freshness are separate observations.
constexpr bool presented(bool direct_api_ok,bool cpu_painted) noexcept {
    return direct_api_ok || cpu_painted;
}
}
