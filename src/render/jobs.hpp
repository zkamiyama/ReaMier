// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/working.hpp"
#include <thread>
#include <future>
#include <map>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <functional>
namespace reamier::detail {
// Batch lifetime owns both reservations and futures. Only ready leaves enter
// this queue. A worker never waits on another task in its own pool.
template<class Key,class T> class Jobs {
    std::mutex mutex;
    std::condition_variable wake;
    std::multimap<int,std::function<void()>> todo;
    std::map<Key,std::shared_future<T>> results;
    std::vector<std::thread> workers;
    bool stopped=false;
    std::uint64_t used=0,limit;
    void run(){
        for(;;){
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock,[&]{return stopped || !todo.empty();});
            if(stopped) return;
            auto it=todo.begin();
            auto job=std::move(it->second);
            todo.erase(it);
            lock.unlock();
            job();
        }
    }
public:
    Jobs(unsigned count,std::uint64_t budget):limit(budget){
        try {
            for(unsigned i=0;i<count;++i) workers.emplace_back([this]{run();});
        } catch(...) { cancel(); throw; }
    }
    void cancel(){
        { std::lock_guard<std::mutex> lock(mutex); stopped=true; todo.clear(); }
        wake.notify_all();
        for(auto& worker:workers) if(worker.joinable()) worker.join();
    }
    ~Jobs(){cancel();}
    std::shared_future<T> find(const Key& key){
        std::lock_guard<std::mutex> lock(mutex);
        auto it=results.find(key);
        return it==results.end()?std::shared_future<T>{}:it->second;
    }
    template<class F> std::shared_future<T> schedule(const Key& key,std::uint64_t cost,int priority,F fn){
        std::lock_guard<std::mutex> lock(mutex);
        if(stopped) return {};
        auto it=results.find(key);
        if(it!=results.end()) return it->second;
        if(!admit_job(used,cost,limit,!workers.empty(),stopped,false)) return {};
        auto task=std::make_shared<std::packaged_task<T()>>(std::move(fn));
        auto result=task->get_future().share();
        results.emplace(key,result);
        todo.emplace(priority,[task]{(*task)();});
        used+=cost;
        wake.notify_one();
        return result;
    }
};
}
