// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <memory>
#include <optional>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>

namespace rv::requests {
using Count=std::uint64_t;
struct Stamp {
    Count epoch=0,id=0,deadline=0;
    bool playing=false;
};
// Only transport termination carries no frame, renderer or UI resources.
// Individual handoffs have already been published to the presentation log.
struct ClockEnd {
    Stamp stamp;
    bool failed=false;
};
constexpr bool retire_clock_end(ClockEnd old,Stamp next,bool transport,Count current,Count now) noexcept {
    return !old.failed && old.stamp.playing && transport && next.playing &&
           old.stamp.epoch<next.epoch && next.epoch==current && now<=next.deadline;
}
constexpr bool fast_present(Stamp request,bool complete) noexcept {
    return request.playing && complete;
}
constexpr bool needs_renewal(Stamp request,Count accepted,Count now) noexcept {
    return request.playing && accepted<request.id && request.deadline<now;
}
constexpr bool admissible(Stamp request,Stamp wanted,Count last,Count now) noexcept {
    return wanted.id && request.epoch==wanted.epoch && request.playing==wanted.playing &&
        request.id>last && request.id<=wanted.id &&
        (request.playing ? now<=request.deadline : request.id==wanted.id);
}
// Worker-side admission. The sole viewer thread advances the epoch before any
// newer stopped frame or incompatible target becomes wanted. The worker uses
// the same gate at the native submission boundary, not its queue's lifetime.
class Admission {
    const std::shared_ptr<std::atomic<Count>> epoch_=std::make_shared<std::atomic<Count>>(1);
public:
    static_assert(std::atomic<Count>::is_always_lock_free,"Viewer admission must not block");
    std::shared_ptr<const std::atomic<Count>> clock() const noexcept {return epoch_;}
    Count epoch() const noexcept {return epoch_->load(std::memory_order_acquire);}
    void invalidate() noexcept {epoch_->fetch_add(1,std::memory_order_acq_rel);}
    bool current(Stamp request) const noexcept {return request.epoch==epoch();}
    // Establish the linearization point of a native queue admission. If an
    // invalidation has already won, do not issue a platform presentation.
    bool commit(Stamp request,Count now) noexcept {
        if(request.playing && now>request.deadline) return false;
        auto expected=request.epoch;
        return epoch_->compare_exchange_strong(expected,request.epoch,std::memory_order_acq_rel);
    }
};
// A single persistent worker, with one active, one replaceable queued and at
// most one finished item. No locks across rendering or native API calls. UI
// calls try_* and recovers on its next timer tick rather than waiting.
template<class Input,class Output> class Worker {
    std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Input> queued_;
    std::optional<Output> finished_;
    bool running_=false,stop_=false;
    std::atomic<bool> exited_{false};
    std::thread thread_;
public:
    template<class Fn,class Retire=std::nullptr_t>
    explicit Worker(Fn function,Retire retire=nullptr):thread_([this,fn=std::move(function),retire]() mutable {
        // fn, and thereby its renderer/device, are destroyed on this worker.
        auto run=[fn=std::move(fn),this,retire]() mutable {
            std::unique_lock<std::mutex> lock(mutex_);
            for(;;) {
                changed_.wait(lock,[&]{
                    if(stop_ || !queued_)return stop_;
                    if(!finished_)return true;
                    // A retired transport can finish between UI polling and
                    // submission. Do not make its successor wait a UI tick.
                    if constexpr(!std::is_same_v<Retire,std::nullptr_t>) {
                        const auto* end=std::get_if<ClockEnd>(&*finished_);
                        return end && retire(*end,*queued_);
                    }
                    return false;
                });
                if(stop_){
                    auto queued=std::exchange(queued_,std::nullopt);
                    auto finished=std::exchange(finished_,std::nullopt);
                    lock.unlock();return; // drain resource-bearing messages on the worker
                }
                // Only the inert ClockEnd alternative can reach here occupied.
                if(finished_)finished_.reset();
                auto next=std::move(*queued_); queued_.reset();running_=true;
                lock.unlock();
                {
                    auto answer=fn(std::move(next));
                    lock.lock();
                    running_=false;
                    if(!stop_) finished_=std::move(answer);
                    lock.unlock(); // release an undelivered lease without holding mailbox lock
                }
                lock.lock();
            }
        };
        {auto execute=std::move(run);execute();}
        exited_.store(true,std::memory_order_release);
    }) {}
    Worker(const Worker&)=delete;
    Worker& operator=(const Worker&)=delete;
    ~Worker() {
        {std::lock_guard<std::mutex> lock(mutex_);stop_=true;}
        changed_.notify_one();
        if(thread_.joinable()) thread_.join(); // plugin unload, or already exited on interactive close
    }
    bool try_submit(Input&& request,std::optional<Input>& replaced) {
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock || stop_) return false;
        replaced=std::move(queued_);
        queued_=std::move(request);
        changed_.notify_one();
        return true;
    }
    std::optional<Output> try_take() {
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock || !finished_) return {};
        auto value=std::exchange(finished_,std::nullopt);
        changed_.notify_one();
        return value;
    }
    void try_close() {
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock || stop_) return;
        stop_=true;changed_.notify_one();
    }
    bool exited() const noexcept {return exited_.load(std::memory_order_acquire);}
};
}
