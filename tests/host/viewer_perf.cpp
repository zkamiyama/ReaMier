// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_perf_export.hpp"
#include "viewer_refresh.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

using namespace reamier::perf;
int main(){
    // Alternating +/- 1 ms audio errors straddle the nearest-slot
    // midpoint. A 30 fps image should stay on every other 60 Hz refresh.
    constexpr Nanoseconds refresh=16'666'667,origin=1'000'000'000;
    rv::RefreshGrid grid;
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
    // 240 Hz: a fresh sample at the previous presentation is eight
    // refreshes from the next 30 fps image, not an obsolete observation.
    constexpr Nanoseconds fast=4'166'667;
    assert(grid.select(origin+8*fast+fast/2,8*fast,origin,fast)==origin+8*fast+fast/2);
    rv::requests::Admission admission;
    rv::requests::Stamp ticket{admission.epoch(),1,200,true};
    Nanoseconds now=100;
    auto timer=[&]{return now;};
    assert(rv::await_slot(admission,ticket,150,timer,[&](auto n){now+=n;}));
    assert(now==150);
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
