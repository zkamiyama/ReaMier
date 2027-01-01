// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_perf_export.hpp"
#include "viewer_refresh.hpp"
#include "viewer_chrome.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

using namespace reamier::perf;
int main(){
    constexpr Nanoseconds refresh=16'666'667,origin=1'000'000'000;
    // Viewer FPS is independent of developer capture. Draining many
    // successful submissions at once must retain the worker timestamps.
    {
        using namespace rv::meter;
        Meter meter;
        meter.begin(Mode::play,origin,60);
        for(unsigned n=0;n<=60;++n)
            meter.present(origin+n*refresh,true,1,n+1,n%5);
        assert(meter.read(origin+60*refresh).tenths==600);
        assert(meter.read(origin+60*refresh).dropped==0);
        meter.present(origin+61*refresh,false,1,62,1);
        meter.present(origin+62*refresh,true,1,63,2);
        meter.present(origin+62*refresh,true,1,63,2);
        const auto dropped=meter.read(origin+62*refresh);
        assert(dropped.warning && dropped.dropped==1 && dropped.tenths==590);
        assert(rv::chrome::meterLabel(dropped)=="59.0 FPS   Drop 1");
        assert(rv::chrome::meterLabel(dropped,true)=="59.0 FPS !1");
        meter.present(origin+63*refresh,true,2,1,8000);
        assert(meter.read(origin+63*refresh).dropped==1);
        assert(meter.read(origin+130*refresh).tenths==0);
        assert(!meter.read(origin+130*refresh).warning);
        meter.begin(Mode::stopped,origin+130*refresh,0);
        assert(meter.read(origin+130*refresh).dropped==1);
        // A new playback clears the retained total. No transport sequence
        // on CPU. Ignore repeat paints and re-anchor on seek or loop wrap.
        meter.begin(Mode::play,origin,30);
        meter.present(origin,true,4,0,8);
        meter.present(origin+refresh,true,4,0,8);
        meter.present(origin+4*refresh,true,4,0,10);
        auto cpu=meter.read(origin+4*refresh);
        assert(cpu.tenths==150 && cpu.dropped==1);
        meter.present(origin+6*refresh,true,4,0,2000);
        meter.present(origin+8*refresh,true,4,0,0);
        assert(meter.read(origin+8*refresh).dropped==1);
        meter.begin(Mode::ram,origin,60);
        meter.preview(origin,1,0);
        meter.preview(origin+60*refresh,55,6);
        assert(meter.read(origin+60*refresh).tenths==540);
        assert(meter.read(origin+60*refresh).dropped==6);
        meter.begin(Mode::play,origin,30000./1001.);
        for(unsigned n=0;n<=120;++n)
            meter.present(origin+n*33'366'667ULL,true,9,n+1,n);
        assert(meter.read(origin+120*33'366'667ULL).tenths==300);
        // An on-the-fly speed change re-anchors the window. Clock sequence
        // numbering may restart even if the player keeps its generation.
        meter.begin(Mode::play,origin,120);
        for(unsigned n=0;n<=300;++n)
            meter.present(origin+n*8'333'333ULL,true,9,n+1,n);
        assert(meter.read(origin+300*8'333'333ULL).tenths==1200);
        assert(meter.read(origin+300*8'333'333ULL).dropped==0);
        // A half-second stall leaves half of the last second empty.
        assert(meter.read(origin+300*8'333'333ULL+500'000'000).tenths==600);
        // Replacing a display target can restart the worker on the exact
        // same frame. Distinguish this from a real one-frame loop.
        meter.begin(Mode::play,origin,60);
        for(unsigned n=0;n<6;++n)
            meter.present(origin+n*refresh,true,n+1,1,7);
        assert(meter.read(origin+6*refresh).tenths<0);
        meter.present(origin+6*refresh,true,6,2,7);
        assert(meter.read(origin+6*refresh).tenths==100);
        meter.present(origin+8*refresh,true,6,4,7);
        assert(meter.read(origin+8*refresh).dropped==1);
    }
    // Alternating +/- 1 ms audio errors straddle the nearest-slot
    // midpoint. A 30 fps image should stay on every other 60 Hz refresh.
    rv::RefreshGrid grid;
    // The chosen slot is a queue midpoint. The first following vblank
    // should be on the audio deadline when both clocks are aligned.
    {
        constexpr Nanoseconds interval=16'666'800;
        const auto due=origin+2*interval;
        const auto desired=reamier::transport_policy::handoff_target(true,due,interval);
        const auto slot=grid.select(desired,2*interval,origin,interval);
        assert(slot && slot+interval/2==due);
        assert(reamier::transport_policy::handoff_target(false,due,interval)==due+interval/2);
        constexpr Nanoseconds odd=16'666'667;
        const auto oddDue=origin+2*odd;
        const auto oddTarget=reamier::transport_policy::handoff_target(true,oddDue,odd);
        assert(oddTarget==origin+odd+odd/2);
        assert(grid.select(oddTarget,2*odd,origin,odd)+(odd-odd/2)==oddDue);
        for(Nanoseconds shift=0;shift<interval;shift+=37'111) {
            const auto target=reamier::transport_policy::handoff_target(true,due+shift,interval);
            const auto next=grid.select(target,2*interval,origin,interval)+interval/2;
            assert(next<=due+shift+interval/2 && due+shift<=next+interval/2);
        }
    }
    Nanoseconds previous=0;
    for(unsigned i=0;i<1800;++i) {
        const auto desired=origin+(2*i+1)*refresh+(i%2 ? 1'000'000 : -1'000'000);
        const auto target=grid.select(desired,2*refresh,origin+2*i*refresh,refresh);
        assert(target && (!i || target-previous==2*refresh));
        previous=target;
        grid.last=target;
    }
    // A real change in the audio position must break the prior phase.
    assert(grid.select(origin+refresh/2,2*refresh,origin,refresh)==origin+refresh/2);
    assert(!grid.select(origin,2*refresh,origin,0));
    assert(!grid.select(origin,refresh,origin,refresh));
    assert(!grid.select(origin,2*refresh,0,refresh));
    assert(!grid.select(origin,2*refresh,origin,13'888'889)); // 72 Hz
    assert(!grid.select(origin,2*refresh,origin+100*refresh,refresh));
    // A 60 fps preview on a 60 Hz display has no spare refresh for
    // midpoint scheduling. Plan the transfer against the audio clock.
    {
        const auto due=origin+2*refresh;
        const auto exact=grid.plan(true,false,due,refresh,origin,refresh);
        assert(exact.slot==due && !exact.refresh);
        const auto ntsc=grid.plan(true,false,due,16'683'333,origin,refresh);
        assert(ntsc.slot==due && !ntsc.refresh);
        const auto paced=grid.plan(true,false,due,2*refresh,origin,refresh);
        assert(paced.slot==due-(refresh-refresh/2) && paced.refresh==refresh);
        assert(!grid.plan(false,false,due,refresh,origin,refresh).slot);
        assert(!grid.plan(true,false,due,refresh,0,refresh).slot);
        assert(!grid.plan(true,false,due,refresh,origin,13'888'889).slot);
    }
    using reamier::transport_policy::playback_frame;
    const auto rounded=std::llround(9.999*30);
    assert(playback_frame(true,rounded,270,300)==299);
    assert(playback_frame(false,rounded,270,300)==300);
    assert(playback_frame(true,270,271,300)==271);
    assert(playback_frame(true,270,271,271)==270);
    assert(playback_frame(true,-3,-2,300)==-3);
    // 240 Hz: a fresh sample at the previous presentation is eight
    // refreshes from the next 30 fps image, not an obsolete observation.
    constexpr Nanoseconds fast=4'166'667;
    assert(grid.select(origin+8*fast+fast/2,8*fast,origin,fast)==origin+8*fast+fast/2);
    rv::requests::Admission admission;
    rv::requests::Stamp ticket{admission.epoch(),1,200,true};
    Nanoseconds now=100;
    auto timer=[&]{return now;};
    {
        using reamier::transport_policy::wake_estimate;
        using reamier::transport_policy::wake_target;
        static_assert(wake_estimate(0,UINT64_MAX)==62'500);
        static_assert(wake_estimate(UINT64_MAX,UINT64_MAX)==500'000);
        static_assert(wake_target(origin,0,500'000)==origin);
        static_assert(wake_target(origin,3'000'000,500'000)==origin-187'500);
        static_assert(wake_target(origin,refresh,UINT64_MAX)==origin-500'000);
        static_assert(wake_target(0,refresh,UINT64_MAX)==0);
        static_assert(wake_target(500'000,refresh,500'000)==500'000);
        Nanoseconds lag=0;
        for(int i=0;i<64;++i)lag=wake_estimate(lag,300'000);
        assert(lag>299'900 && lag<=300'000);
        assert(wake_target(origin,refresh,lag)+300'000-origin<100);
        using reamier::transport_policy::arm_slot;
        static_assert(arm_slot(0,15'000'000,1'000'000)==14'000'000);
        static_assert(arm_slot(15'000'000,15'000'000,5'200'000)==0);
        static_assert(arm_slot(15'000'000,20'000'000,5'200'000)==14'800'000);
        static_assert(arm_slot(0,1,2)==0 && arm_slot(1,2,2)==0);
        using reamier::transport_policy::frame_deadline;
        static_assert(frame_deadline(85,33)==32);
        static_assert(frame_deadline(32,50)==32);
        static_assert(frame_deadline(UINT64_MAX,0)==0);
        static_assert(frame_deadline(UINT64_MAX,UINT64_MAX)==UINT64_MAX-1);
        // A transfer may finish after its frame was superseded even
        // though the generation and the 85 ms audio sample are valid.
        rv::requests::Stamp frame{admission.epoch(),1,frame_deadline(85,33),true};
        assert(admission.commit(frame,32));
        assert(!admission.commit(frame,33));
        assert(!rv::await_slot(admission,frame,1,[]{return 34ULL;},[](auto){assert(false);}));
        assert(admission.current(frame));
    }
    assert(rv::await_slot(admission,ticket,150,timer,[&](auto n){now+=n;}));
    assert(now==150);
    // Correction during the fence/slot wait revokes this handoff without
    // invalidating the live playback epoch or the next frame.
    std::atomic<std::uint64_t> published{4};
    rv::PhaseGuard planned{&published,4};
    assert(!rv::await_slot(admission,ticket,160,timer,[&](auto n){
        now+=n;published.store(5);
    },planned));
    assert(!planned.current() && admission.current(ticket));
    assert(rv::await_slot(admission,ticket,170,timer,[&](auto n){now+=n;},{&published,5}));
    assert(!rv::await_slot(admission,ticket,190,timer,[&](auto n){now+=n;admission.invalidate();}));
    ticket.epoch=admission.epoch();
    assert(!rv::await_slot(admission,ticket,200,timer,[&](auto){now=201;}));
    assert(!rv::await_slot(admission,ticket,220,timer,[&](auto){assert(false);}));
    Capture trace;
    assert(!trace.tick(1).id);
    trace.start(100);
    Row row;row.ticket=trace.tick(103);row.event=Event::submitted;row.at=105;
    assert(row.ticket.id && trace.append(row));
    row.event=completion(false,true);
    assert(row.event==Event::stale && trace.append(row));
    row.direct_api_ok=true;
    assert(trace.append(row)); // Native API success is not acceptance.
    row.event=Event::accepted;
    row.direct_api_ok=false;
    assert(trace.append(row)); // Accepted without any output bytes.
    row.frame_to_paint=true;
    assert(trace.append(row));
    row.frame_to_paint=false;
    row.event=Event::stale;
    row.direct_api_ok=true;
    row.resident_viewer_hit=true;
    row.present_begin=110;
    row.present_end=112;
    row.sampled_frame=-2;
    row.sequence=4294967297ULL;
    row.clocked=true;
    row.transfer_ready=111;row.slot=111;row.queue_begin=112;row.refresh=17;
    row.at=117;
    assert(trace.append(row));
    row.event=Event::accepted;
    row.resident_viewer_hit=false;
    row.decodes=4;
    row.composes=1;
    assert(trace.append(row));
    std::ostringstream csvlog;csv(trace,csvlog);
    assert(csvlog.str().find("request_id,event,tick_ns")!=std::string::npos);
    assert(csvlog.str().find(",stale,3,5,")!=std::string::npos);
    std::istringstream lines(csvlog.str());
    std::string line;
    const auto check_tail=[&](const std::string& expected) {
        assert(std::getline(lines,line));
        assert(line.size()>=expected.size() && line.substr(line.size()-expected.size())==expected);
    };
    check_tail(",resident_viewer_hit,presented,present_begin_ns,present_end_ns,sampled_frame,sequence,decodes,composes,clocked,transfer_ready_ns,slot_ns,queue_begin_ns,refresh_ns");
    for(int handoff:{0,0,1,0,1}) check_tail(",0,"+std::to_string(handoff)+",0,0,0,0,0,0,0,0,0,0,0");
    check_tail(",1,1,10,12,-2,4294967297,0,0,1,11,11,12,17");
    check_tail(",0,1,10,12,-2,4294967297,4,1,1,11,11,12,17");
    assert(!trace.tick(100+Capture::duration).id && !trace.append(row));
    trace.start(400);
    assert(!trace.append(row));
    const auto last=row.ticket.id;
    row.ticket=trace.tick(400);
    assert(row.ticket.id>last);
    for(std::size_t n=0;n<Capture::capacity;++n) assert(trace.append(row));
    assert(trace.full() && !trace.active() && !trace.append(row) && trace.size()==Capture::capacity);
    assert(completion(true,false)==Event::failed && completion(true,true)==Event::accepted);
    Sample local;
    {
        Binding scope(&local);
        Scope interval(Stage::worker);
        std::thread helper([sample=current]{
            assert(current==nullptr);
            Binding bound(sample);
            current->record(Stage::source_pull_mlt,99);
        });
        helper.join();
        assert(current==&local);
    }
    assert(!current);
    auto values=local.read();
    assert(values[unsigned(Stage::source_pull_mlt)].wall_ns==99 && values[unsigned(Stage::source_pull_mlt)].count==1);
    assert(values[unsigned(Stage::worker)].count==1 && values[unsigned(Stage::original_demux)].count==0);
    local.reset();
    assert(local.read()[unsigned(Stage::source_pull_mlt)].count==0);
    int a,b,c,d,e,checks=0;
    while(std::cin>>a>>b>>c>>d>>e){
        if(a==2) {
            const auto wanted=e==0 ? Event::accepted : e==1 ? Event::stale : Event::failed;
            assert(completion(b,c)==wanted);
        } else assert(belongs(a,b,c,d)==bool(e));
        ++checks;
    }
    assert(checks==0 || checks==132);
    std::cout<<checks<<" Lean/C++ Viewer trace ownership and outcome cases; fixed-capacity export and joined context passed\n";
}
