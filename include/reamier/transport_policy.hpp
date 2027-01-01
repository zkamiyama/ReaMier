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

// The heartbeat grants a maximum lifetime. An image superseded by its
// successor expires earlier, even when a transfer is already in flight.
constexpr std::uint64_t frame_deadline(std::uint64_t sampleDeadline,std::uint64_t nextDue) noexcept {
    if(!nextDue)return 0;
    return sampleDeadline<nextDue ? sampleDeadline : nextDue-1;
}

// Rounding a sample just inside either loop boundary can select a frame
// outside the loop. All playback paths share the same half-open range.
constexpr std::int64_t playback_frame(bool loopActive,std::int64_t rounded,
                                      std::int64_t first,std::int64_t after) noexcept {
    if(!loopActive || first<0 || after<=first)return rounded;
    return rounded<first ? first : rounded>=after ? after-1 : rounded;
}

// Queue half a refresh before the audio due time for aligned presentation.
// Preserve the later midpoint otherwise. Zero requests ordinary pacing (ns).
constexpr std::uint64_t handoff_target(bool align,std::uint64_t due,std::uint64_t refresh) noexcept {
    if(refresh<3'000'000 || refresh>25'000'000)return 0;
    const auto half=refresh/2;
    // The grid rounds the slot down, so the remaining half rounds up.
    const auto untilVblank=refresh-half;
    if(align)return due>untilVblank?due-untilVblank:0;
    return due>UINT64_MAX-half?0:due+half;
}

// Prefer the predicted refresh across midpoint jitter. If the audio clock
// drifts farther than 3/4 of a refresh, return to the nearest slot.
// Zero requests ordinary pacing when the grid is invalid.
constexpr std::uint64_t choose_slot(std::uint64_t desired,std::uint64_t earlier,
                                    std::uint64_t refresh,std::uint64_t predicted) noexcept {
    if(!earlier || desired<earlier || desired-earlier>=refresh ||
       refresh>UINT64_MAX-earlier)return 0;
    const auto later=earlier+refresh;
    const auto left=desired-earlier,right=later-desired;
    // floor(3 * refresh / 4) without overflowing at UINT64_MAX.
    const auto limit=(refresh/4)*3+(refresh%4)*3/4;
    if(predicted==earlier && left<=limit)return earlier;
    if(predicted==later && right<=limit)return later;
    return left<=right?earlier:later;
}

// Use ordinary pacing if the next refresh would outlive the audio sample.
constexpr std::uint64_t eligible_slot(std::uint64_t slot,std::uint64_t deadline) noexcept {
    return slot<=deadline?slot:0;
}

// Bounded feedback for a worker waiting on a display-grid midpoint.
// The slot used for diagnostics stays unchanged. A direct audio deadline
// (refresh == 0) or an uninitialised estimate has no early allowance.
constexpr std::uint64_t wake_estimate(std::uint64_t prior,std::uint64_t delay) noexcept {
    constexpr std::uint64_t cap=500'000;
    return (7*(prior<cap?prior:cap)+(delay<cap?delay:cap))/8;
}
constexpr std::uint64_t wake_target(std::uint64_t slot,std::uint64_t refresh,
                                     std::uint64_t estimate) noexcept {
    const auto bound=estimate<500'000?estimate:500'000;
    const auto margin=refresh/16<bound?refresh/16:bound;
    return slot>margin ? slot-margin : slot;
}

// A cancellation check need not move an already armed timer.
constexpr std::uint64_t arm_slot(std::uint64_t armed,std::uint64_t target,std::uint64_t now) noexcept {
    return now<target && armed!=target ? target-now : 0;
}

// A wait does not extend the lease granted by the last audio observation.
constexpr bool can_present(bool current,bool playing,std::uint64_t now,
                           std::uint64_t target,std::uint64_t deadline) noexcept {
    return current && playing && target && now>=target && now<=deadline;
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
