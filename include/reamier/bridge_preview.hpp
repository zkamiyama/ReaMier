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
constexpr unsigned horizon(unsigned elapsed) noexcept {
    return elapsed>=7?8u:elapsed+1;
}
constexpr unsigned slots(bool fast,std::uint64_t pixels,std::uint64_t limit) noexcept {
    if(!pixels || pixels>limit/8)return 1;
    return fast && pixels<=limit/16?4u:2u;
}
constexpr bool evict_before(bool left_future,bool right_future,
                            std::uint64_t left_touch,std::uint64_t right_touch) noexcept {
    return left_future!=right_future ? !left_future : left_touch<right_touch;
}

// REAPER requests video ahead of the audible transport, sometimes in
// bursts. Forecast from adjacent *requests*, never advance on wall time.
// A repeat is a poll for the same image, not proof of forward movement.
struct Window {
    std::uint64_t generation=0;
    double rate=0,last=0;
    double next[4]{};
    unsigned count=0,steps=0,lead=1,faster=0;

    // Match the nanosecond resolution of Time::from_seconds. Always
    // derive predictions from the original request to avoid drift.
    static double key(double t) noexcept {
        return std::abs(t)<1e10 ? std::round(t*1e9)/1e9 : t;
    }
    bool contains(double t) const noexcept {
        for(unsigned i=0;i<count;++i)if(next[i]==t)return true;
        return false;
    }
    template<class Ready>
    unsigned missing(Ready ready) const noexcept {
        unsigned i=0;
        while(i<count && ready(next[i]))++i;
        return i;
    }
    // The number of forward requests observed during a render estimates
    // how far ahead to start. A single fast cache hit must not immediately
    // shorten that lead. No timer, sleep or growing queue is involved.
    void completed(unsigned start) noexcept {
        const auto wanted=horizon(steps-start);
        if(wanted>=lead || ++faster>=3){
            lead=wanted;
            faster=0;
        }
    }
    // A longer lead skips unreachable timestamps, never reserves more
    // pictures. Preserve an image in flight or already ready until due.
    template<class Ready>
    void retarget(unsigned capacity,Ready ready) noexcept {
        if(capacity>4)capacity=4;
        unsigned used=0;
        for(unsigned i=0;i<count && used<capacity;++i)
            if(next[i]>key(last) && ready(next[i]))next[used++]=next[i];
        count=used;
        for(unsigned step=lead;step<=8 && count<capacity;++step){
            const auto t=key(last+step/rate);
            if(contains(t))continue;
            unsigned i=count++;
            while(i && t<next[i-1]){
                next[i]=next[i-1];
                --i;
            }
            next[i]=t;
        }
    }
    // True means old jobs and cache entries must be retired. The new
    // observation is already the first anchor after the discontinuity.
    template<class Ready>
    bool observe(double t,double fps,std::uint64_t token,unsigned capacity,Ready ready) noexcept {
        const bool playing=token!=0;
        const bool same=token==generation && (!playing || rate==fps);
        const bool repeat=same && playing && key(t)==key(last);
        const bool advance=same && playing && fps>=1 && fps<=240 &&
            std::abs((t-last)*fps-1)<=1e-5;
        generation=token;
        rate=fps;
        last=t;
        if(advance) {
            ++steps;
            retarget(capacity,ready);
        } else if(!repeat){
            count=steps=faster=0;
            lead=1;
        }
        else if(count>capacity)count=capacity;
        return !same || (playing && !repeat && !advance);
    }
};
} // namespace reamier::bridge_preview
