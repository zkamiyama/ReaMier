// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/preview_ram_quota.hpp"
#include "../../src/host/preview_ram_settings.hpp"
#include <atomic>
#include <iostream>
#include <thread>
using namespace reamier::preview_ram;
int main(){
    std::uint64_t used,a,b,cap;
    bool yes,next;
    unsigned comparisons=0;
    while(std::cin>>used>>a>>b>>cap>>yes>>next){
        if(admit(used,a,cap)!=yes || admit(used+a,b,cap)!=next) return 1;
        ++comparisons;
    }
    if(comparisons!=729)return 2;
    auto pool=std::make_shared<Quota>();
    pool->configure(4,false);
    std::atomic<unsigned> ready{},done{},won{};
    std::atomic<bool> go{},leave{};
    const auto share=[&]{
        ++ready;
        while(!go.load()) std::this_thread::yield();
        auto token=Lease::take(pool,Tier::history,4);
        if(token)++won;
        ++done;
        while(!leave.load())std::this_thread::yield();
    };
    std::thread p(share),q(share);
    while(ready<2)std::this_thread::yield();
    go=true;
    while(done<2)std::this_thread::yield();
    const bool one=won==1 && pool->used(Tier::history)==4;
    pool->configure(0,false);
    const bool kept=pool->used(Tier::history)==4 && !Lease::take(pool,Tier::history,1);
    auto visible=Lease::take(pool,Tier::delivery,4);
    leave=true;p.join();q.join();
    if(!one || !kept || !visible || pool->used(Tier::history))return 3;
    auto scratch=Lease::take(pool,Tier::scratch,4);
    if(!scratch || scratch.move_to(Tier::history) || pool->used(Tier::scratch)!=4)return 4;
    pool->configure(8,false);
    if(!scratch.move_to(Tier::history) || !scratch.resize(6) || pool->used(Tier::scratch) ||
       pool->used(Tier::history)!=6 || scratch.resize(9))return 5;
    pool->configure(0,true);
    pool->observe({64*GiB,10*GiB});
    const auto high=pool->limit(Tier::history);
    const auto nominal=pool->configured_history();
    pool->observe({64*GiB,2*GiB-1});
    const auto cut=pool->limit(Tier::history);
    pool->observe({64*GiB,3*GiB-1});
    const auto still=pool->limit(Tier::history);
    pool->observe({64*GiB,10*GiB});
    // Only the next allocation needs free memory. Existing six charged
    // bytes are already reflected in the OS's reported availability.
    if(nominal!=32*GiB || high!=8*GiB+6 || cut || still ||
       pool->limit(Tier::history)!=high || pool->used(Tier::history)!=6)return 6;
    pool->observe({64*GiB,48*GiB});
    auto cached=Lease::take(pool,Tier::history,32*GiB-6);
    pool->observe({64*GiB,16*GiB});
    if(!cached || pool->limit(Tier::history)!=32*GiB ||
       Lease::take(pool,Tier::history,1))return 13;
    cached.reset();
    pool->observe({64*GiB,2*GiB+17});
    auto last=Lease::take(pool,Tier::history,17);
    if(!last || Lease::take(pool,Tier::history,1))return 14;
    last.reset();
    pool->configure(24,false);
    pool->observe({64*GiB,45*GiB});
    if(pool->limit(Tier::history)!=24 || pool->automatic())return 7;
    auto next_visible=Lease::take(pool,Tier::delivery,1);
    const auto rejected=Lease::take(pool,Tier::delivery,1);
    if(!next_visible || rejected || pool->used(Tier::delivery)!=5)return 8;
    visible.reset();
    auto delivery_again=Lease::take(pool,Tier::delivery,1);
    const auto observed=pool->last_observation();
    if(!delivery_again || observed.total!=64*GiB || observed.available!=45*GiB ||
       pool->used(Tier::delivery)!=2)return 9;
    reamier::RendererOptions opts;
    using reamier::host::read_preview_performance;
    using reamier::host::preview_performance;
    if(!opts.auto_preview_ram || preview_performance(opts).find("Auto,")!=0 ||
       estimate({128*GiB,unknown})!=64*GiB || estimate({})!=512*MiB)return 15;
    if(!read_preview_performance("512,8,1,2,1024",opts,{}) || opts.auto_preview_ram ||
       opts.preview_bytes!=512*MiB || preview_performance(opts)!="512,8,1,2,1024")return 10;
    if(!read_preview_performance("Auto,8,1,2,1024",opts,{64*GiB,10*GiB}) || !opts.auto_preview_ram ||
       opts.preview_bytes!=32*GiB || preview_performance(opts)!="Auto,8,1,2,1024")return 11;
    if(read_preview_performance("Auto,8,1,2,1025",opts,{}) || !opts.auto_preview_ram ||
       !read_preview_performance("0,8,1,2,1024",opts,{}) || opts.preview_bytes ||
       opts.auto_preview_ram || preview_performance(opts)!="0,8,1,2,1024")return 12;
    opts.preview_quota=pool;
    if(!reamier::host::read_preview_dialog("Auto|0|1|1|1024|Default",opts) ||
       !opts.auto_preview_ram || opts.preview_bytes!=32*GiB)return 16;
    std::cout<<comparisons<<" shared Preview quota Lean cases; simultaneous claims, pressure, retained charges, manual 0 and delivery passed\n";
}
