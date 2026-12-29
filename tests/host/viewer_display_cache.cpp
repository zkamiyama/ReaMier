// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_display_cache.hpp"
#include <iostream>
using namespace rv::ram;
using reamier::Time;
namespace pr=reamier::preview_ram;
static void check(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
int main() try {
    check(capacity(1800,3840*2160,512ULL<<20)==16,"4K RGBA8 capacity");
    check(capacity(900,3840*2160,16ULL<<30)==517,"64-bit budget");
    auto range=selection(1.,2.,Time(30000,1001));
    check(range.first==30 && range.count==30,"Fractional rate selection");
    check(selection(2./30,3./30,30).count==1,"Exclusive end");
    check(selection(1.,1.,30).count==0 && selection(1.,0.,30).count==0,"Invalid selection");
    check(!start(4,3,true) && !start(4,4,false) && start(4,4,true),"Only play completed prefix");
    check(loop(10,4,8)==10 && loop(10,4,7)==13,"Loop skipped or duplicated end");
    auto q=std::make_shared<pr::Quota>();q->configure(4*16*16*3,false);
    Cache cache;cache.scope(1,q);
    auto usage=[&]{return q->used(pr::Tier::history);};
    auto add=[&](int n,std::int64_t protect=-1){
        auto p=cache.reserve(16,16,protect);
        if(!p)return false;
        p->gpu.rgba.assign(16*16*4,n);
        return cache.commit(n,p,true,true);
    };
    auto bad=cache.reserve(16,16);
    check(bad && !cache.commit(0,bad,true,true),"Partial pixels published");
    bad->gpu.rgba.resize(1024);
    check(!cache.commit(0,bad,false,true) && !cache.commit(0,bad,true,false),"Cancelled pixels published");
    cache.scope(2,q);
    check(!cache.commit(0,bad,true,true),"Stale scope published");
    bad.reset();
    check(!usage() && add(0) && add(1) && add(2) && usage()==3072,"Shared charges");
    auto held=cache.lookup(0);
    check(held && add(3) && !cache.lookup(1) && cache.lookup(0),"LRU");
    cache.clear();
    check(usage()==1024 && held->gpu.rgba.front()==0,"Lost consumer reservation");
    held.reset();
    check(add(9,9) && add(10,9) && add(11,9) && !add(12,9),"Evicted the loop while filling");
    auto state=cache.inventory();
    check(state->spans.size()==1 && state->spans[0]==std::make_pair(std::int64_t(9),std::int64_t(12)),"Incorrect ranges");
    cache.scope(3,q);
    check(!usage() && !cache.lookup(9),"Edit kept stale cache");
    auto bridge=pr::Lease::take(q,pr::Tier::history,2048);
    check(add(1) && !add(2,1),"Bypassed Bridge budget");
    bridge.reset();
    q->configure(0,false);cache.scope(3,q);
    check(!cache.lookup(1) && !usage() && !add(1),"Manual zero");
    q->configure(4096,false);
    check(add(0),"Recovery");
    q->observe({4096,1});cache.scope(3,q);
    check(!usage() && !cache.lookup(0),"Pressure");
    std::cout<<"Viewer SDR cache: selection, loop, LRU, held RAM, pressure, edit and stale publication passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
