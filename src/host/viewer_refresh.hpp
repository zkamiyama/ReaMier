// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_requests.hpp"
#include "reamier/transport_policy.hpp"
#include "reamier/scrub_policy.hpp"

namespace rv {
// The display clock sets the phase within a refresh, never the frame
// number. The latter remains derived from the REAPER audio timeline.
struct RefreshGrid {
    using Ns=std::uint64_t;
    struct Plan {Ns slot=0,refresh=0;};
    Ns last=0;
    Ns select(Ns desired,Ns period,Ns vblank,Ns refresh,bool interactive=false) const noexcept {
        const bool one=reamier::scrub_policy::one_to_one(interactive,period,refresh);
        if(!vblank || refresh<3'000'000 || refresh>25'000'000 ||
           (!one && period<refresh) || period>100'000'000 || desired<2*refresh ||
           desired>UINT64_MAX-2*refresh)return 0;
        const auto distance=desired>vblank?desired-vblank:vblank-desired;
        // The next frame can be many refreshes away on a fast monitor.
        if(distance>period+3*refresh)return 0;
        const auto beats=(period+refresh/2)/refresh;
        const auto stride=beats*refresh;
        // Only near-integer cadence, e.g. 30 fps at 60 or 59.94 Hz.
        if((beats<2 && !one) || (period>stride?period-stride:stride-period)>period/400)return 0;
        // Queue halfway between vblanks. A small shift in either the audio
        // sample or the vblank timestamp must not alternate 1 and 3 beats.
        const auto phase=(vblank%refresh+refresh/2)%refresh;
        const auto earlier=desired-(desired%refresh+refresh-phase)%refresh;
        const auto later=earlier+refresh;
        Ns predicted=0;
        if(last && last<desired && UINT64_MAX-last>=stride) {
            const auto next=last+stride;
            auto nearNext=[&](Ns t){return (t>next?t-next:next-t)<refresh/4;};
            if(nearNext(earlier))predicted=earlier;
            if(nearNext(later))predicted=later;
        }
        return reamier::transport_policy::choose_slot(desired,earlier,refresh,predicted);
    }
    Plan plan(bool align,bool interactive,Ns due,Ns period,Ns vblank,Ns refresh) const noexcept {
        // At 1:1 there is no spare refresh. Keep the audio due time, but
        // start decode and transfer early enough to hand off at that time.
        // A zero refresh in the trace distinguishes this from a DWM slot.
        if(vblank && reamier::scrub_policy::one_to_one(align,period,refresh) &&
           refresh>=3'000'000 && refresh<=25'000'000 &&
           (due>vblank?due-vblank:vblank-due)<=period+3*refresh)return {due,0};
        const auto desired=reamier::transport_policy::handoff_target(align,due,refresh);
        return {select(desired,period,vblank,refresh,interactive),refresh};
    }
};

// Borrowed only for this synchronous handoff. The worker owns the
// transport until the Vulkan transfer and presentation have returned.
struct PhaseGuard {
    const std::atomic<std::uint64_t>* published=nullptr;
    std::uint64_t planned=0;
    bool current() const noexcept {
        return !published || reamier::scrub_policy::allow_present(
            published->load(std::memory_order_acquire),planned);
    }
};
template<class Now,class Pause>
bool await_slot(requests::Admission& gate,requests::Stamp stamp,std::uint64_t target,
                Now now,Pause pause,PhaseGuard phase={}) {
    if(!target || !stamp.playing || target>stamp.deadline)return false;
    for(;;) {
        const auto time=now();
        if(!gate.current(stamp) || !phase.current())return false;
        if(time>=target)
            return reamier::transport_policy::can_present(gate.current(stamp),stamp.playing,time,target,stamp.deadline);
        pause(target-time);
    }
}
}
