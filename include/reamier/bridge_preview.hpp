// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>

namespace reamier::bridge_preview {
// Only one queued job. 0 = leave the worker idle, 1 = render this
// request, 2 = prepare the next missing frame in the live window.
constexpr unsigned plan(bool playing,bool continuous,bool hit,bool allowed,bool next_ready) noexcept {
    if(playing && continuous && allowed)return next_ready?0u:2u;
    return hit?0u:1u;
}
constexpr bool deliver(bool playing,bool hit,bool recent) noexcept {
    return hit || (!playing && recent);
}

// REAPER requests video ahead of the audible transport, sometimes in
// bursts. Forecast from adjacent *requests*, never advance on wall time.
// A repeat is a poll for the same image, not proof of forward movement.
struct Window {
    std::uint64_t generation=0;
    double rate=0,last=0;
    double next[2]{};
    unsigned count=0;

    // Match the nanosecond resolution of Time::from_seconds. Always
    // derive predictions from the original request to avoid drift.
    static double key(double t) noexcept {
        return std::abs(t)<1e10 ? std::round(t*1e9)/1e9 : t;
    }
    bool contains(double t) const noexcept {
        return (count && t==next[0]) || (count>1 && t==next[1]);
    }
    // True means old jobs and cache entries must be retired. The new
    // observation is already the first anchor after the discontinuity.
    bool observe(double t,double fps,std::uint64_t token,bool two) noexcept {
        const bool playing=token!=0;
        const bool same=token==generation && (!playing || rate==fps);
        const bool repeat=same && playing && key(t)==key(last);
        const bool advance=same && playing && fps>=1 && fps<=240 &&
            std::abs((t-last)*fps-1)<=1e-5;
        generation=token;
        rate=fps;
        last=t;
        if(advance) {
            next[0]=key(t+1/fps);
            next[1]=key(t+2/fps);
            count=two?2:1;
        } else if(!repeat)count=0;
        else if(!two && count>1)count=1;
        return !same || (playing && !repeat && !advance);
    }
};
} // namespace reamier::bridge_preview
