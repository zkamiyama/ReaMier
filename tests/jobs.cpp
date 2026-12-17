// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/render/jobs.hpp"
#include <atomic>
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
    std::cout<<"jobs passed\n";
}
