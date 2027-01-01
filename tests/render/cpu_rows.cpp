// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/render/cpu_rows.hpp"
#include <atomic>
#include <array>
#include <chrono>
#include <future>
#include <limits>
#include <thread>
#include <stdexcept>
using namespace reamier::detail;

// Retain the team from another thread. A contender must keep making progress
// without waiting for the owner, then resume at exactly the first undone row.
static void contention(bool releaseEarly) {
    RowTeam team(2);
    std::promise<void> entered,release;
    auto started=entered.get_future();
    const auto ready=release.get_future().share();
    std::thread owner([&] {
        auto hold=[&](unsigned begin,unsigned) {
            if(!begin)entered.set_value();
            if(ready.wait_for(std::chrono::seconds(10))!=std::future_status::ready)
                std::terminate(); // A blocking contender must fail the test.
        };
        team.run(64,hold);
    });
    if(started.wait_for(std::chrono::seconds(10))!=std::future_status::ready)
        std::terminate();
    constexpr unsigned h=257;
    std::array<std::atomic<unsigned>,h> hits{};
    for(auto& count:hits)count.store(0);
    const auto caller=std::this_thread::get_id();
    unsigned firstEnd=0;
    auto work=[&](unsigned begin,unsigned end) {
        if(begin>=end || end>h)std::terminate();
        if(!begin) {
            if(std::this_thread::get_id()!=caller || firstEnd)std::terminate();
            firstEnd=end;
            if(releaseEarly) {
                release.set_value();
                owner.join();
            }
        }
        for(unsigned y=begin;y<end;++y)++hits[y];
    };
    team.run(h,work);
    if(!releaseEarly) {
        release.set_value();
        owner.join();
    }
    for(auto& count:hits)if(count!=1)throw std::runtime_error("Repeated or omitted row");
    if(firstEnd!=17)throw std::runtime_error("Contender committed to an entire serial pass");
}

int main() {
    constexpr auto high=std::numeric_limits<unsigned>::max();
    if(contested_end(high,high-1)!=high || contested_end(high,0)!=high/16+1)
        throw std::runtime_error("Stripe overflow");
    contention(true);
    contention(false);
    auto runtime=row_runtime();
    auto check=[]{
        for(unsigned h:{1u,17u,1081u,2160u}) {
            std::array<std::atomic<unsigned>,2160> hits;
            for(auto& v:hits) v.store(0);
            parallel_rows(1920,h,[&](unsigned begin,unsigned end){
                if(begin>=end || end>h) std::terminate();
                for(auto i=begin;i<end;++i) ++hits[i];
            });
            for(unsigned i=0;i<h;++i) if(hits[i]!=1) std::terminate();
        }
    };
    std::thread other(check);
    for(int i=0;i<40;++i) check();
    other.join();
}
