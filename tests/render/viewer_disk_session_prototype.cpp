// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_disk_session_prototype.hpp"
#include <exception>
#include <iostream>

using namespace viewer_disk_experiment;
namespace {
using Clock=std::chrono::steady_clock;
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
template<class F> void eventually(F f,const char* why) {
    const auto deadline=Clock::now()+std::chrono::seconds(3);
    while(!f()){if(Clock::now()>deadline)throw std::runtime_error(why);
               std::this_thread::sleep_for(std::chrono::milliseconds(1));}
}
}
void exercise(const Bytes& pixels,std::uint32_t width,std::uint32_t height){
    const auto n=pixels.size();
    const auto record=n+header_bytes;
    auto quota=std::make_shared<Quota>();quota->configure(4*n,false);
    History disabled,zero(true,0,quota);
    auto origin=Key{zero.epoch(),0,100,width,height};
    const auto frame=clone(quota,pixels.data(),n);
    auto other_quota=std::make_shared<Quota>();other_quota->configure(4*n,false);
    auto wrong_account=clone(other_quota,pixels.data(),n);
    require(frame && !disabled.capture(origin,frame,true) && !zero.capture(origin,frame,true) &&
           !zero.request(origin) && !zero.stats().opened,"Default/zero opened a file");
    {
        History too_small(true,record-1,quota);
        too_small.bind_scope(origin.scope);
        auto denied=origin;denied.epoch=too_small.epoch();
        require(!too_small.capture(denied,frame,true) && !too_small.take(denied) && !too_small.stats().opened,
                "Byte cap admitted an oversized record");
    }

    History disk(true,record*2,quota);
    disk.bind_scope(origin.scope);origin.epoch=disk.epoch();
    eventually([&]{return disk.stats().low_priority;},"Optional worker did not acquire low scheduling priority");
    require(!disk.capture(origin,frame,false) && !disk.capture(origin,wrong_account,true),"Unadmitted or wrong-quota source accepted");
    require(!disk.take(origin),"Empty lookup claimed a hit");
    const auto submit=[&](Key k){
        const auto before=disk.stats().written;
        eventually([&]{return disk.capture(k,frame,true);},"Capture not scheduled");
        eventually([&]{return disk.stats().written>before;},"Anonymous write did not commit");
    };
    submit(origin);

    // Model an asynchronous I/O request blocked away from the foreground.
    disk.hold_test_io(true);
    eventually([&]{return disk.request(origin);},"Delayed read not scheduled");
    eventually([&]{return disk.test_io_running();},"Delayed worker did not start");
    require(!disk.take(origin) && !disk.request(origin),"An unfinished read was treated as ready");
    disk.hold_test_io(false);
    Picture hit;
    eventually([&]{hit=disk.take(origin);return bool(hit);},"Ready download not published");
    require(hit->pixels==pixels && quota->used(Tier::history)==2*n &&
            disk.stats().bytes==record,"Read differs, lease or actual disk bytes wrong");
    auto retained=std::move(hit);
    auto stale=origin;
    // Three independent invalidation causes: project/source/epoch, pressure,
    // playback; every invalidation causes prior exact keys to fail closed.
    disk.invalidate();
    eventually([&]{return !disk.stats().bytes;},"Invalidation did not reclaim disk records");
    require(!disk.take(stale) && !disk.capture(stale,frame,true),"Stale project/epoch found");
    require(quota->used(Tier::history)==2*n,"Active reader lease reclaimed on invalidate");
    retained.reset();
    require(quota->used(Tier::history)==n,"Released reader left stale host charge");
    disk.bind_scope(200);
    auto current=Key{disk.epoch(),1,200,width,height};
    submit(current);
    auto neither=current;++neither.scope;
    require(!disk.take(neither) && !disk.request(neither),"Other device/settings scope used prior bytes");
    disk.bind_scope(neither.scope);
    require(!disk.take(current) && !disk.request(current),"A device/settings change retained the former scope");
    current.scope=neither.scope;current.epoch=disk.epoch();
    submit(current);
    disk.pressure(true);
    require(!disk.capture(current,frame,true) && !disk.request(current),"Pressure admitted optional work");
    eventually([&]{return !disk.stats().bytes;},"Pressure did not reclaim its anonymous files");
    disk.pressure(false);
    current.epoch=disk.epoch();
    submit(current);
    disk.playback(true);
    require(!disk.capture(current,frame,true) && !disk.request(current),"Playback admitted optional work");
    disk.playback(false);
    eventually([&]{return !disk.stats().bytes;},"Playing did not reclaim its experiment records");
    current.epoch=disk.epoch();

    // Force real cap reclamation without touching non-owned paths.
    submit(current);auto second=current;++second.frame;submit(second);
    auto third=second;++third.frame;submit(third);
    require(disk.stats().bytes==2*record && disk.stats().evicted>=1,"File bound was not enforced");
    require(!disk.take(current),"Evicted key was reused");

    // True payload mutation on an existing owned file and true truncation.
    for(auto damage:{History::Damage::flip,History::Damage::truncate,History::Damage::missing}){
        current.frame+=10;submit(current);
        const auto old=disk.stats();
        eventually([&]{return disk.inject(current,damage);},"Fault not scheduled");
        eventually([&]{return disk.request(current);},"Corrupt record not requested");
        if(damage==History::Damage::missing){
            eventually([&]{return disk.stats().evicted>old.evicted;},"Missing test never removed");
        }else eventually([&]{return disk.stats().corrupt>old.corrupt;},"Actual file corruption not detected");
        require(!disk.take(current),"Fault yielded a ready picture instead of fallback");
    }

    current.frame+=10;submit(current);
    disk.hold_test_io(true);
    eventually([&]{return disk.request(current);},"Stale read not scheduled");
    eventually([&]{return disk.test_io_running();},"Stale read did not start");
    disk.invalidate();
    require(!disk.take(current),"In-flight stale state reached foreground");
    disk.hold_test_io(false);
    eventually([&]{return !disk.stats().bytes;},"In-flight invalidation failed to purge");
    require(disk.stats().corrupt==2 && disk.stats().read==1 && disk.stats().written>=8,
            "Failure witnesses never exercised real I/O");
    std::cout<<"Session RAW prototype: "<<n
             <<" exact bytes, output lease, delayed readiness, stale scopes, zero/pressure, bounded reclaim and file corruption passed\n";
}

#ifdef REAMIER_VULKAN_RAW_TEST
#include "viewer_ram_transfer.hpp"
#endif
int main(){
    try {
#ifdef REAMIER_VULKAN_RAW_TEST
        viewer_ram_test::verify(true,[](const Bytes& pixels,int w,int h){
            exercise(pixels,std::uint32_t(w),std::uint32_t(h));
        });
#else
        Bytes pixels(960*540*16);
        for(std::size_t i=0;i<pixels.size();++i)pixels[i]=std::uint8_t((i>>3)*31+(i/97)*73);
        exercise(pixels,960,540);
#endif
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
