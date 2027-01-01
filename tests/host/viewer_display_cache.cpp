// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_archive.hpp"
#include <chrono>
#include <iostream>
#include <thread>
using namespace rv::ram;
using reamier::Time;
namespace pr=reamier::preview_ram;
static void check(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
template<class Try> static bool eventually(Try attempt){
    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    do {
        if(attempt())return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(std::chrono::steady_clock::now()<end);
    return false;
}
static void cold_history(bool canvas,bool compress){
    // One hot frame and 128 bytes left. A solid frame fits after LZ4.
    // Without compression a one-frame disk ring must take the retirement.
    auto q=std::make_shared<pr::Quota>();
    q->configure(1152,false);
    Cache cache;cache.scope(7,q);
    Archive archive;archive.configure(7,q,compress?0:1024,compress);
    {
        auto first=cache.reserve(16,16);
        check(bool(first),"Cold fixture allocation");
        if(canvas)first->canvas.assign(256,0x112233);
        else first->gpu.rgba.assign(1024,0x77);
        check(cache.commit(4,first,true,true),"Cold fixture publication");
    }
    Saved old;
    auto previous=cache.inventory();
    check(cache.published()==previous,"Coverage must reuse the published inventory without walking the cache");
    auto next=cache.reserve(16,16,5,6,[&](Index key,Saved frame){
        check(key==4 && q->used(tier)==1024,"Retirement displaced the incoming reservation");
        old=std::move(frame);
    });
    check(!cache.published(),"Evicted frames leaked through the published inventory");
    check(next && old && !previous->current && q->used(pr::Tier::scratch)==1024 && !cache.inventory()->frames,
          "Retirement was not charged or was still marked ready");
    check(eventually([&]{return archive.offer(4,old);}),"Archive never accepted retirement");
    old.reset();
    check(eventually([&]{
        if(canvas)return archive.restore_canvas(4,!compress,*next);
        auto restored=archive.find(4,!compress);
        if(!restored)return false;
        next->gpu.rgba=restored->rgba;
        return true;
    }),"Retired pixels could not be restored");
    check(next->valid() && (canvas?next->canvas==std::vector<unsigned>(256,0x112233):
          next->gpu.rgba==std::vector<std::uint8_t>(1024,0x77)),"Cold pixels changed");
    check(q->used(tier)<=1152 && (q->used(tier)>1024)==compress,
          "Cold history was not charged against remaining shared quota");
    check(!archive.find(4,false) || (!canvas && compress),"Disk or CPU entry reused as GPU RAM");
    archive.configure(8,q,1024,true);
    check(!archive.find(4,true) && !archive.restore_canvas(4,true,*next),"Retired pixels crossed epochs");
    next.reset();
    check(eventually([&]{return !q->used(tier) && !q->used(pr::Tier::scratch);}),
          "Cold reset leaked RAM");
}
int main() try {
    for(bool canvas:{false,true})for(bool compress:{false,true})cold_history(canvas,compress);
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
        p->gpu.rgba.assign(16*16*4,static_cast<std::uint8_t>(n));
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
    check(state->current && state->spans.size()==1 && state->spans[0]==std::make_pair(std::int64_t(9),std::int64_t(12)),"Incorrect ranges");
    cache.scope(3,q);
    check(!usage() && !cache.lookup(9) && !state->current,"Edit kept stale cache");
    auto bridge=pr::Lease::take(q,pr::Tier::history,2048);
    check(add(1) && !add(2,1),"Bypassed Bridge budget");
    bridge.reset();
    q->configure(0,false);cache.scope(3,q);
    check(!cache.lookup(1) && !usage() && !add(1),"Manual zero");
    q->configure(4096,false);
    check(add(0),"Recovery");
    q->observe([]{return pr::HostRam{4096,1};});cache.scope(3,q);
    check(!usage() && !cache.lookup(0),"Pressure");
    q->observe([]{return pr::HostRam{8*pr::GiB,4*pr::GiB};});
    q->configure(1024,false);
    check(add(0),"Pressure recovery");
    held=cache.lookup(0);
    check(held && !add(1) && cache.lookup(0)==held && cache.inventory()->frames==1,
          "Failed reserve discarded the only pinned frame");
    q->configure(0,false);
    check(!cache.lookup(0) && !cache.inventory()->frames && usage()==1024,
          "Manual zero retained stale coverage or released a visible frame");
    held.reset();
    check(!usage(),"Visible frame charge survived final release");
    q->configure(2048,false);
    check(add(0),"Could not reserve after releasing last reader");
    auto pending=cache.reserve(16,16);
    check(bool(pending),"Could not reserve replacement");
    pending->canvas.assign(256,0x102030);
    q->observe([]{return pr::HostRam{8*pr::GiB,pr::GiB};});
    check(!cache.commit(1,pending,true,true) && !cache.inventory()->frames && !cache.lookup(0),
          "Pressure during transfer exposed stale coverage");
    pending.reset();
    check(!usage(),"Pressure left a stale reservation");
    q->observe([]{return pr::HostRam{8*pr::GiB,4*pr::GiB};});
    pending=cache.reserve(16,16);
    check(bool(pending),"Could not reserve after pressure");
    pending->gpu.rgba.resize(1024);
    pending->canvas.reserve(256);
    check(!cache.commit(1,pending,true,true),"Uncharged secondary allocation published");
    std::cout<<"Viewer SDR cache: selection, loop, LRU, held RAM, pressure, edit and stale publication passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
