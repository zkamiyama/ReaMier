// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system_memory.hpp"
#include "../render/idle_threads.hpp"
#include "reamier/renderer.hpp"
#include "reamier/vulkan_heap_quota.hpp"
#ifdef __linux__
#include <sys/resource.h>
#endif

namespace rv::idle {
// Only called by the dedicated idle thread, never the timer or an audio
// callback. A denied priority change leaves the admission checks in place.
inline void lower_priority() noexcept {
    reamier::idle_policy::dedicated_worker=true;
#ifdef _WIN32
    const auto thread=GetCurrentThread();
    if(!SetThreadPriority(thread,THREAD_MODE_BACKGROUND_BEGIN)) {
        const auto priority=GetThreadPriority(thread);
        if(priority!=THREAD_PRIORITY_ERROR_RETURN && priority>THREAD_PRIORITY_LOWEST)
            SetThreadPriority(thread,THREAD_PRIORITY_LOWEST);
    }
#elif defined(__linux__)
    // Linux nice values are per-thread. Do not raise an existing lower priority.
    if(getpriority(PRIO_PROCESS,0)<10)setpriority(PRIO_PROCESS,0,10);
#endif
}

struct CpuSample {
    std::uint64_t total=0,idle=0;
};
inline CpuSample cpu_sample() {
#ifdef _WIN32
    FILETIME idle{},kernel{},user{};
    if(GetSystemTimes(&idle,&kernel,&user)) {
        const auto ticks=[](FILETIME time) {
            return (std::uint64_t(time.dwHighDateTime)<<32)|time.dwLowDateTime;
        };
        // GetSystemTimes already includes idle time in kernel time.
        return {ticks(kernel)+ticks(user),ticks(idle)};
    }
#elif defined(__linux__)
    std::ifstream stat("/proc/stat");
    std::string label;
    std::uint64_t user,nice,system,idle,wait,irq,softirq,steal;
    // Guest times are included in user/nice. Treat I/O wait as busy.
    if(stat>>label>>user>>nice>>system>>idle>>wait>>irq>>softirq>>steal && label=="cpu")
        return {user+nice+system+idle+wait+irq+softirq+steal,idle};
#endif
    return {};
}
constexpr bool cpu_room(CpuSample before,CpuSample after) noexcept {
    if(!before.total || before.idle>before.total || after.total<=before.total ||
       after.idle<before.idle)return false;
    const auto total=after.total-before.total,idle=after.idle-before.idle;
    return idle<=total && idle>=total/4+(total%4!=0);
}
constexpr std::uint64_t backoff_ns(std::uint64_t work) noexcept {
    return std::clamp<std::uint64_t>(work/4,4'000'000,50'000'000);
}
inline bool gpu_room(const reamier::RendererOptions& options,std::uint64_t bytes) noexcept {
    if(options.backend==reamier::RenderBackend::cpu)return true;
    // Device allocations still go through Vulkan heap pressure and budget
    // checks. Do not query the driver on the presentation or host thread.
    auto cap=options.buffer_limit;
    reamier::gpu_memory::Pool::Stats used{};
    if(options.heap_quota) {
        cap=std::min(cap,options.heap_quota->configured());
        used=options.heap_quota->stats();
    }
    // Leave at least one eighth of the working allowance to foreground work.
    const auto room=cap-cap/8;
    return cap && used.working<=room && used.optional<=room-used.working &&
           bytes<=room-used.working-used.optional;
}
struct Room {bool cpu=false,gpu=false,ram=false;};
class Resources {
    using Clock=std::chrono::steady_clock;
    Clock::time_point sampled{},resume{};
    CpuSample previous{};
    bool spare=false;
public:
    // Sample cumulative loads across requests. Never sleep to measure a
    // delta, and do not use a reading taken before a long foreground job.
    Room probe(const reamier::RendererOptions& options,std::uint64_t bytes,std::uint64_t working=0) noexcept {
        using namespace reamier::preview_ram;
        try {
            const auto& q=options.preview_quota;
            if(!q)return {};
            reamier::host::sample_preview_ram(q);
            const auto now=Clock::now();
            if(!previous.total || now-sampled>=std::chrono::milliseconds(100)) {
                const auto current=cpu_sample();
                spare=now-sampled<=std::chrono::seconds(3) && cpu_room(previous,current);
                previous=current;sampled=now;
            }
            const auto cap=q->limit(Tier::history),used=q->used(Tier::history);
            const auto available=q->last_observation().available;
            // With bytes == 0 keep an exactly full cache, but never authorize
            // new background allocations at the expense of resident entries.
            // Scratch belongs to the full composition even when only a
            // small display canvas is retained. Count it against host
            // headroom, never against the user's history allowance.
            const bool ram=cap && used<=cap && bytes<=cap-used &&
                (available==unknown || (available>=reserve && bytes<=available-reserve &&
                                         working<=available-reserve-bytes));
            return {spare && now>=resume,gpu_room(options,bytes),ram};
        } catch(...) {
            return {};
        }
    }
    // The full job time includes GPU completion. Pace the next optional
    // submission without sleeping or holding a decoder or queue lock.
    void finish(std::uint64_t elapsed_ns) noexcept {
        resume=Clock::now()+std::chrono::nanoseconds(backoff_ns(elapsed_ns));
    }
};
}
