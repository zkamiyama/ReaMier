// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/model.hpp"
#include "jobs.hpp"
#include <memory>
#include <tuple>
#include <stdexcept>

namespace reamier::detail {
struct Region {
    int x,y,right,bottom;
    bool contains(Region q) const {
        return covers_demand(x,right,q.x,q.right) && covers_demand(y,bottom,q.y,q.bottom);
    }
};
using DemandKey=std::tuple<std::string,std::size_t,Time,int,int,int,int,int,int,int,int>;

// One immutable scene per generation. Ready leaves may run on the pool.
// A synchronous pull can join another producer, including its exception.
// Follow the wait graph before blocking so even a cross-thread cycle fails.
template<class T> class DemandGraph {
    using Value=std::shared_ptr<const T>;
    using Thread=std::thread::id;
    struct Entry { Region bounds; Value data; };
    struct Flight { Thread owner; std::shared_future<Value> result; };
    std::map<DemandKey,Entry> ready;
    std::map<DemandKey,Flight> running;
    std::map<Thread,Thread> waiting;
    std::mutex mutex;
    std::size_t used=0, requests=0;
    std::unique_ptr<Jobs<DemandKey,Value>> pool;
    bool cyclic(Thread current,Thread owner) const {
        for(;;) {
            if(owner==current) return true;
            auto it=waiting.find(owner);
            if(it==waiting.end()) return false;
            owner=it->second;
        }
    }
public:
    std::uint64_t joins=0;
    void begin(unsigned workers,std::uint64_t budget) {
        if(workers && budget && !pool) {
            try { pool=std::make_unique<Jobs<DemandKey,Value>>(workers,budget); }
            catch(const std::system_error&) { return; } // use caller thread
        }
        if(pool) pool->reset(budget);
    }
    void clear() {
        if(pool) pool->reset(0);
        ready.clear();
        used=requests=0;
    }
    std::uint64_t scheduled() const {return pool?pool->scheduled:0;}
    std::uint64_t joined() const {return joins+(pool?pool->joined:0);}
    std::uint64_t peak() const {return pool?pool->peak:0;}
    template<class F> bool prefetch(const DemandKey& key,std::uint64_t cost,int priority,F fn) {
        if(!pool) return false;
        return pool->schedule(key,cost,priority,std::move(fn)).valid();
    }
    Value consume(const DemandKey& key) {
        if(!pool) return {};
        auto future=pool->find(key);
        if(!future.valid()) return {};
        auto data=future.get();
        pool->release(key);
        return data;
    }
    template<class Compute>
    Value pull(const DemandKey& key,Region wanted,Region actual,std::size_t bytes,
               std::size_t limit,Compute compute,bool terminal=false) {
        if(!actual.contains(wanted)) throw std::invalid_argument("Invalid render region");
        const Thread self=std::this_thread::get_id();
        std::unique_lock<std::mutex> lock(mutex);
        auto it=ready.find(key);
        if(it!=ready.end() && it->second.bounds.contains(wanted)) return it->second.data;
        auto found=running.find(key);
        const bool present=found!=running.end();
        const int route=route_demand(false,present && cyclic(self,found->second.owner),present,
                                     demand_room(running.size()<64,terminal,requests<16384));
        if(!route) throw std::runtime_error("Cyclic or excessive render dependencies");
        if(route==1) {
            auto other=found->second.result;
            waiting.emplace(self,found->second.owner);
            ++joins;
            lock.unlock();
            other.wait();
            lock.lock();
            waiting.erase(self);
            return other.get();
        }
        if(!terminal) ++requests; // only expandable nodes spend recursion fuel
        std::promise<Value> owner;
        running.emplace(key,Flight{self,owner.get_future().share()});
        lock.unlock();
        try {
            auto value=std::make_shared<const T>(compute());
            lock.lock();
            if(bytes && can_reserve(used,bytes,limit) && ready.size()<512 &&
               ready.emplace(key,Entry{actual,value}).second) used+=bytes;
            owner.set_value(value);
            running.erase(key);
            return value;
        } catch(...) {
            if(!lock.owns_lock()) lock.lock();
            owner.set_exception(std::current_exception());
            running.erase(key);
            throw;
        }
    }
};
}
