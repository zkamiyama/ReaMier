// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/working.hpp"
#include <condition_variable>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace reamier::detail {
// Workers only run ready nodes. Keep the result charged until the ordered
// consumer takes it, including the time it spends waiting behind a slow node.
template<class Key,class T> class Jobs {
    using Result=std::shared_future<T>;
    struct Slot { Result value; std::uint64_t bytes; };
    std::mutex mutex;
    std::condition_variable wake, idle;
    std::multimap<int,std::function<void()>> todo;
    std::map<Key,Slot> results;
    std::vector<std::thread> workers;
    bool stopped=false;
    unsigned active=0;
    std::uint64_t used=0,limit;
    void run() {
        std::unique_lock<std::mutex> lock(mutex);
        for(;;) {
            wake.wait(lock,[&]{return stopped || !todo.empty();});
            if(stopped) return;
            auto it=todo.begin();
            auto job=std::move(it->second);
            todo.erase(it);
            ++active;
            lock.unlock();
            job(); // packaged_task forwards exceptions to all consumers
            job={};
            lock.lock();
            if(!--active) idle.notify_all();
        }
    }
public:
    std::uint64_t scheduled=0, joined=0, peak=0;
    Jobs(unsigned count,std::uint64_t budget):limit(budget) {
        try {
            for(unsigned i=0;i<count;++i) workers.emplace_back([this]{run();});
        } catch(...) { cancel(); throw; }
    }
    // The frame owner calls reset before releasing the immutable snapshot.
    // Unstarted jobs receive broken_promise and never touch the next frame.
    void reset(std::uint64_t budget) {
        std::unique_lock<std::mutex> lock(mutex);
        todo.clear();
        idle.wait(lock,[&]{return !active;});
        results.clear();
        used=0;
        limit=budget;
    }
    void cancel() {
        { std::lock_guard<std::mutex> lock(mutex); stopped=true; todo.clear(); }
        wake.notify_all();
        for(auto& worker:workers) if(worker.joinable()) worker.join();
    }
    ~Jobs(){cancel();}
    Result find(const Key& key) {
        std::lock_guard<std::mutex> lock(mutex);
        auto it=results.find(key);
        return it==results.end()?Result{}:it->second.value;
    }
    void release(const Key& key) {
        std::lock_guard<std::mutex> lock(mutex);
        auto it=results.find(key);
        if(it!=results.end() && it->second.value.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            used-=it->second.bytes;
            results.erase(it);
        }
    }
    template<class F> Result schedule(const Key& key,std::uint64_t cost,int priority,F fn) {
        std::lock_guard<std::mutex> lock(mutex);
        if(stopped) return {};
        auto it=results.find(key);
        if(it!=results.end()) { ++joined; return it->second.value; }
        if(!admit_job(used,cost,limit,!workers.empty(),stopped,false) || results.size()>=512) return {};
        auto task=std::make_shared<std::packaged_task<T()>>(std::move(fn));
        auto result=task->get_future().share();
        results.emplace(key,Slot{result,cost});
        try { todo.emplace(priority,[task]{(*task)();}); }
        catch(...) { results.erase(key); throw; }
        used+=cost;
        ++scheduled;
        peak=std::max(used,peak);
        wake.notify_one();
        return result;
    }
};
}
