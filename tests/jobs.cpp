// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/render/jobs.hpp"
#include <atomic>
#include "../src/render/demand.hpp"
#include <cassert>
#include <iostream>
using namespace reamier::detail;
int main(){
    Jobs<int,int> pool(2,12);
    std::atomic<int> calls{0};
    std::promise<void> gate;
    auto release=gate.get_future().share();
    auto a=pool.schedule(1,6,0,[&]{++calls;release.wait();return 41;});
    auto b=pool.schedule(1,6,0,[]{return -1;});
    auto c=pool.schedule(2,6,1,[]{return 1;});
    if(!c.valid() || c.wait_for(std::chrono::seconds(3))!=std::future_status::ready) {gate.set_value();return 1;}
    auto d=pool.schedule(3,1,0,[]{return 2;});
    gate.set_value();
    if(d.valid() || a.get()+c.get()!=42 || b.get()!=41 || calls!=1) return 2;
    Jobs<int,int> serial(1,8);
    auto error=serial.schedule(1,2,0,[]()->int{throw std::runtime_error("bad input");});
    try{error.get();return 3;}catch(const std::runtime_error&){}
    serial.cancel();
    if(serial.schedule(2,2,0,[]{return 5;}).valid()) return 4;
    Jobs<int,int> ordered(1,10);
    std::promise<void> claimed,run;
    auto start=run.get_future().share();
    auto first=ordered.schedule(1,4,0,[&]{claimed.set_value();start.wait();return 0;});
    claimed.get_future().wait();
    std::atomic<int> serialNumber{0};
    auto speculative=ordered.schedule(2,4,reamier::job_priority(true,false),[&]{return ++serialNumber;});
    auto current=ordered.schedule(3,2,reamier::job_priority(false,true),[&]{return ++serialNumber;});
    run.set_value();
    if(current.get()!=1 || speculative.get()!=2 || first.get()!=0) return 8;
    ordered.release(1);
    if(!ordered.schedule(4,4,0,[]{return 1;}).valid()) return 9;
    DemandGraph<int> graph;
    DemandKey key{"node",1,reamier::Time(0),2,2,4,2,0,0,2,2};
    Region region{0,0,2,2};
    std::promise<void> entered,finish;
    auto hold=finish.get_future().share();
    std::atomic<int> work{0};
    auto read=[&]{
        return graph.pull(key,region,region,4,4,[&]{
            if(++work==1) entered.set_value();
            hold.wait();
            return 19;
        });
    };
    auto one=std::async(std::launch::async,read);
    entered.get_future().wait();
    auto two=std::async(std::launch::async,read);
    bool blocked=two.wait_for(std::chrono::milliseconds(100))==std::future_status::timeout;
    finish.set_value();
    if(!blocked || *one.get()!=19 || *two.get()!=19 || work!=1) return 5;
    ++std::get<1>(key);
    try {
        graph.pull(key,region,region,4,4,[&]{return *read();});
        return 6;
    }catch(const std::runtime_error&){}
    if(*read()!=19 || work!=2) return 7;
    std::cout<<"jobs passed\n";
}
