// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <limits>

namespace rv::decode_trace {
constexpr std::uint64_t delta(std::uint64_t before,std::uint64_t after) {
    // If a backend resets/replaces its counters we cannot attribute its old
    // tally. Zero means no new *observed* work, never a missing picture.
    return after>=before ? after-before : 0;
}
constexpr std::uint64_t sum(std::uint64_t a,std::uint64_t b) {
    constexpr auto max=std::numeric_limits<std::uint64_t>::max();
    return a>max-b ? max : a+b;
}
struct Work {
    std::uint64_t cpu=0,gpu=0,original=0;
    constexpr void add(std::uint64_t cb,std::uint64_t ca,std::uint64_t gb,std::uint64_t ga) {
        cpu=sum(cpu,delta(cb,ca));
        gpu=sum(gpu,delta(gb,ga));
    }
};
// Called only inside the Viewer generation acceptance gate. During playback
// the just-presented frame may legitimately trail the continuously moving clock.
constexpr bool attributable(bool same_snapshot,bool playing,bool same_stopped_frame) {
    return same_snapshot && (playing || same_stopped_frame);
}
}
