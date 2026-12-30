// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_idle_resources.hpp"
#include "reamier/pipeline_activity.hpp"
#include "reamier/pipeline_policy.hpp"
#include "reamier/point_registry.hpp"
#include "reamier/viewer_perf.hpp"
#include <cstdlib>
#include <string>
#include <string_view>

namespace rv {
// One foreground Engine per Viewer. Never give its progress channel or its
// permission to the separate idle-frame renderer, exports or another tab.
struct PipelineStatus {
    std::shared_ptr<reamier::pipeline::Activity> activity=std::make_shared<reamier::pipeline::Activity>();
    std::atomic<std::uint64_t> rendering{0};
    bool enabled=true;
    PipelineStatus() {
        if(const auto* flag=std::getenv("REAMIER_EFFECT_PREWARM"))enabled=std::string_view(flag)!="0";
        activity->lower_priority=idle::lower_priority;
        // Only the compiler thread samples system resources. A fresh pair
        // of observations is required after a long interruption.
        activity->spare=[last=idle::CpuSample{},stamp=std::uint64_t{}]() mutable noexcept {
            try {
                const auto now=reamier::perf::ns();
                const auto cpu=idle::cpu_sample();
                const bool room=reamier::perf::elapsed(stamp,now)<=3'000'000'000 &&
                    idle::cpu_room(last,cpu);
                last=cpu;stamp=now;
                if(!room)return false;
                const auto available=reamier::host::system_memory().available;
                return available!=reamier::preview_ram::unknown && available>=reamier::preview_ram::reserve;
            } catch(...) {return false;}
        };
    }
    // Host timer only. A compile already inside a driver call can finish,
    // but the next one requires a renewed permit.
    std::uint64_t quiet_since=0;
    void interrupt() noexcept {
        quiet_since=0;
        activity->allow(false);
    }
    bool allow(std::uint64_t now,bool stopped,bool free,bool healthy) noexcept {
        if(!enabled || !stopped || !free || !healthy)quiet_since=0;
        else if(!quiet_since)quiet_since=now;
        const bool quiet=quiet_since && reamier::perf::elapsed(quiet_since,now)>=800'000'000;
        const bool grant=reamier::pipeline::permit(stopped,quiet,free,healthy);
        activity->allow(grant);
        return grant;
    }
    int tracked=0,phase=-1;
    std::string message;
    bool update(std::uint64_t wanted,std::uint64_t now) {
        // Request IDs increase across epoch and tab changes. Read the ID
        // running on the worker, not the one merely queued to replace it.
        const bool current=wanted && rendering.load(std::memory_order_acquire)==wanted;
        const int id=current?activity->effect.load(std::memory_order_acquire):0;
        const auto began=id>0?activity->started_ns.load(std::memory_order_relaxed):0;
        const auto ms=reamier::perf::elapsed(began,now)/1'000'000;
        const bool visible=reamier::pipeline::show(current && began,id,ms);
        const int next=visible?int(((ms-100)/80)%8):-1;
        if(next==phase && (!visible || tracked==id))return false;
        if(visible && tracked!=id)message=std::string("Compiling ")+reamier::point_name(reamier::PointId(id))+"...";
        tracked=visible?id:0;phase=next;
        return true;
    }
};
}
