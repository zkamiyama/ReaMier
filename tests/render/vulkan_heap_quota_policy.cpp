// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/vulkan_heap_quota.hpp"
#include <iostream>
#include <thread>
using namespace reamier;
using namespace gpu_memory;
int main() {
    std::uint64_t n,r,d,u,expected,optional;
    unsigned count=0;
    while(std::cin>>n>>r>>d>>u>>expected>>optional){
        const auto hard=cap(n*preview_ram::MiB,r*preview_ram::MiB,d?Area::dedicated:Area::system);
        if(hard!=expected*preview_ram::MiB || optional_cap(hard,n*preview_ram::MiB,u*preview_ram::MiB,Area::system)/preview_ram::MiB!=optional)
            return 1;
        ++count;
    }
    if(count!=600)return 2;
    Pool p;Identity key;key.device[0]=1;key.driver[0]=3;
    Layout layout;layout.count=2;layout.sizes[0]=1024;layout.sizes[1]=4096;
    auto bridge=p.bind(key,layout);
    auto viewer=p.bind(key,layout);
    auto other_physical=key;other_physical.device[0]=2;
    auto other_driver=key;other_driver.driver[0]=22;
    auto bad_layout=layout;bad_layout.flags[0]=1;
    if(!bridge[0] || bridge[0]!=viewer[0] || bridge[0]==viewer[1] ||
       p.bind(other_physical,layout)[0]==bridge[0] || p.bind(other_driver,layout)[0]==bridge[0] ||
       p.bind({},layout)[0] || p.bind(key,bad_layout)[0] || p.stats().adapters!=3)return 3;
    std::atomic<unsigned> ready{},done{},winners{};
    std::atomic<bool> go{},retire{};
    auto compete=[&](std::shared_ptr<Heap> h){
        ++ready;
        while(!go)std::this_thread::yield();
        auto first=Lease::take(h,80,Kind::working,128,16);
        if(first)++winners;
        ++done;
        while(!retire)std::this_thread::yield();
    };
    std::thread one(compete,bridge[0]),two(compete,viewer[0]);
    while(ready!=2)std::this_thread::yield();
    go=true;
    while(done!=2)std::this_thread::yield();
    const bool safe=winners==1 && bridge[0]->used()==80 && p.stats().working==80;
    auto staging=Lease::take(bridge[0],16,Kind::optional,128,16);
    auto retiring=std::move(staging);
    const bool held=!staging && retiring && p.stats().optional==16 &&
        !Lease::take(viewer[0],1,Kind::optional,128,16) &&
        !Lease::take(viewer[0],33,Kind::working,128,16);
    retire=true;one.join();two.join();
    if(!safe || !held || bridge[0]->used()!=16 || p.stats().working)return 4;
    retiring.reset();
    if(bridge[0]->used() || p.stats().optional || optional_cap(128,0,0,Area::dedicated) ||
       optional_cap(128,0,0,Area::software)!=16)return 5;
    std::cout<<count<<" Lean heap policy cases; identity/layout, two observers, retirement and foreground allowance passed\n";
}
