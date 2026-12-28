// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_perf_export.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
#include <thread>

using namespace reamier::perf;
int main(){
    Capture trace;
    assert(!trace.tick(1).id);
    trace.start(100);
    Row row;row.ticket=trace.tick(103);row.event=Event::submitted;row.at=105;
    assert(row.ticket.id && trace.append(row));
    row.event=completion(false,true);
    assert(row.event==Event::stale && trace.append(row));
    row.direct_api_ok=true;
    assert(trace.append(row)); // Native API success is not acceptance.
    std::ostringstream csvlog;csv(trace,csvlog);
    assert(csvlog.str().find("request_id,event,tick_ns")!=std::string::npos);
    assert(csvlog.str().find(",stale,3,5,")!=std::string::npos);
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
