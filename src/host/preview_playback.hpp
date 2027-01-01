// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/preview_sync.hpp"
#include <atomic>
#include <cstdint>

namespace reamier::host {
struct PreviewTiming {
    int ms=0;
    double speed=0,left=0,right=0;
    bool suspended=false;
    double position(double time,bool offline=false) const noexcept {
        return preview_sync::position(time,ms,speed>0,offline,speed,left,right);
    }
};

// The host timer is the sole writer. Each project owns a separate channel,
// independent of the scene revision, frame cache, render jobs and audio.
class PreviewPlayback {
    using Sequence=std::uint64_t;
    static_assert(std::atomic<Sequence>::is_always_lock_free &&
                  std::atomic<int>::is_always_lock_free &&
                  std::atomic<double>::is_always_lock_free);
    std::atomic<Sequence> sequence_{0};
    std::atomic<int> ms_{0},suspended_{0};
    std::atomic<double> speed_{0},left_{0},right_{0};
public:
    static constexpr bool stable(Sequence before,Sequence after) noexcept {
        return before==after && !(before&1);
    }
    bool current(Sequence generation) const noexcept {
        return stable(generation,sequence_.load());
    }
    // Sequential consistency puts the two sequence reads and all payload
    // accesses in one order. Bounded reads. No mutex or host call on the Bridge.
    void publish(PreviewTiming current) noexcept {
        if(ms_==current.ms && speed_==current.speed && suspended_==current.suspended &&
           left_==current.left && right_==current.right)return;
        ++sequence_;
        suspended_=current.suspended;
        ms_=current.ms;
        speed_=current.speed;
        left_=current.left;
        right_=current.right;
        ++sequence_;
    }
    // A failed read cannot authorize the bridge to sample unshifted video.
    bool read(PreviewTiming& out,Sequence& token) const noexcept {
        for(int attempt=0;attempt<2;++attempt) {
            const auto before=sequence_.load();
            if(before&1)continue;
            const PreviewTiming state{ms_.load(),speed_.load(),left_.load(),right_.load(),suspended_.load()!=0};
            if(current(before)) {
                out=state;
                token=before;
                return true;
            }
        }
        return false;
    }
    double position(double time,bool offline=false) const noexcept {
        PreviewTiming timing;
        Sequence token;
        return !offline && read(timing,token) && !timing.suspended ? timing.position(time) : time;
    }
};
} // namespace reamier::host
