// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "idle_threads.hpp"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <memory>
#include <system_error>
#include <thread>
#include <vector>

namespace reamier::detail {
inline unsigned stripe_end(unsigned h,unsigned y,unsigned step) {
    return y>=h ? h : y+std::min(step,h-y);
}

// At most 16 claims per job, with useful work between attempts. Round up
// without overflowing for large heights.
inline unsigned contested_end(unsigned h,unsigned first) noexcept {
    return stripe_end(h,first,h/16+unsigned(h%16!=0));
}

inline unsigned cpu_lanes() {
    const unsigned cores=std::thread::hardware_concurrency();
    unsigned limit=std::min(8u,cores>1 ? cores-1 : 1u);
    if(const char* env=std::getenv("REAMIER_CPU_THREADS")) {
        char* end=nullptr;
        auto n=std::strtoul(env,&end,10);
        if(n && !*end && n<limit) limit=unsigned(n);
    }
    return idle_policy::worker_threads(limit);
}

// One shared team. Contenders work on their calling thread until a claim succeeds.
// Callbacks are nonthrowing, synchronous and own disjoint output rows.
class RowTeam {
    std::mutex owner,gate;
    std::condition_variable wake,done;
    std::vector<std::thread> workers;
    unsigned pending=0,height=0,step=1;
    unsigned long long generation=0;
    bool stopping=false;
    std::atomic<unsigned long long> next{0};
    void* context=nullptr;
    void (*invoke)(void*,unsigned,unsigned)=nullptr;

    void drain() noexcept {
        for(;;) {
            auto y=next.fetch_add(step,std::memory_order_relaxed);
            if(y>=height) return;
            invoke(context,unsigned(y),stripe_end(height,unsigned(y),step));
        }
    }
    void worker() {
        unsigned long long seen=0;
        std::unique_lock<std::mutex> lock(gate);
        for(;;) {
            wake.wait(lock,[&]{return stopping || generation!=seen;});
            if(stopping) return;
            seen=generation;
            lock.unlock();
            drain();
            lock.lock();
            if(--pending==0) done.notify_one();
        }
    }
public:
    explicit RowTeam(unsigned lanes) {
        workers.reserve(lanes-1);
        try {
            for(unsigned i=1;i<lanes;++i) workers.emplace_back([this]{worker();});
        } catch(const std::system_error&) {
            // Keep any workers created before resource exhaustion.
        }
    }
    ~RowTeam() {
        { std::lock_guard<std::mutex> lock(gate); stopping=true; }
        wake.notify_all();
        for(auto& w:workers) w.join();
    }
    template<class F> void run(unsigned h,F& f) {
        if(!h)return;
        if(workers.empty()) { f(0,h); return; }
        unsigned first=0;
        std::unique_lock<std::mutex> claim(owner,std::defer_lock);
        while(!claim.try_lock()) {
            // No access to the active owner's dispatch state. Finish a
            // disjoint prefix locally and offer only the suffix to the team.
            const auto end=contested_end(h,first);
            f(first,end);
            if(end==h)return;
            first=end;
        }
        std::unique_lock<std::mutex> lock(gate);
        height=h;
        step=std::max(1u,(h-first)/(4*(unsigned(workers.size())+1)));
        next=first;
        context=&f;
        invoke=[](void* p,unsigned a,unsigned b){ (*static_cast<F*>(p))(a,b); };
        pending=unsigned(workers.size());
        ++generation;
        lock.unlock();
        wake.notify_all();
        drain();
        lock.lock();
        done.wait(lock,[&]{return pending==0;});
        context=nullptr;
    }
};
// Renderer instances share a lazy pool and release it before plugin unload.
struct RowRuntime {
    std::once_flag once;
    std::unique_ptr<RowTeam> team;
};
inline std::shared_ptr<RowRuntime> row_runtime() {
    static std::mutex mutex;
    static std::weak_ptr<RowRuntime> weak;
    std::lock_guard<std::mutex> lock(mutex);
    auto runtime=weak.lock();
    if(!runtime) weak=runtime=std::make_shared<RowRuntime>();
    return runtime;
}
template<class F> void parallel_rows(unsigned w,unsigned h,F f) {
    if(!w || !h) return;
    if(h<2 || std::size_t(w)*h<65536) { f(0,h); return; }
    const unsigned lanes=cpu_lanes();
    if(lanes==1) { f(0,h); return; }
    auto r=row_runtime();
    std::call_once(r->once,[&]{ r->team=std::make_unique<RowTeam>(lanes); });
    r->team->run(h,f);
}
}
