// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/native_coverage.hpp"
#include <iostream>
using namespace reamier;
using namespace reamier::native_coverage;
int main() {
    char op; unsigned rows=0;
    while(std::cin>>op) {
        bool expect;
        if(op=='r') {
            bool scope,live,ready,verified;
            if(!(std::cin>>scope>>live>>ready>>verified>>expect) ||
               covered(scope,live,ready,verified)!=expect)return 1;
        } else if(op=='i') {
            int frame,left,right;
            if(!(std::cin>>frame>>left>>right>>expect) ||
               bool(project(Time(frame),Time(1),double(left),double(right),120))!=expect)return 2;
        } else if(op=='s') {
            bool known,same;
            if(!(std::cin>>known>>same>>expect) || source_matches(known,same)!=expect)return 3;
        } else return 3;
        ++rows;
    }
    if(rows!=110)return 4;
    Mailbox box;
    Inventory a; a.epoch=1;a.state=State::ready;
    a.gpu.push(Time(0));a.gpu.push(Time(1));box.stage(a);
    auto mark=box.read(1);
    if(!mark || mark->state!=State::waiting || mark->gpu.count)return 5;
    box.approve(1);mark=box.read(1);
    if(!mark || mark->gpu.count!=2)return 6;
    const auto serial=mark->serial;
    box.stage(a);box.approve(1);
    if(box.read(1)->serial!=serial)return 7;
    a.gpu={};a.gpu.push(Time(2));a.ramPending=true;
    box.stage(a);mark=box.read(1);
    if(!mark || mark->gpu.count || !mark->ramPending)return 8;
    box.approve(1);mark=box.read(1);
    if(!mark || mark->gpu.count!=1 || mark->ram.count)return 9;
    a.ramPending=false;a.ram.push(Time(2));box.stage(a);
    if(box.read(1)->ram.count)return 10;
    box.approve(1);
    if(box.read(1)->ram.count!=1)return 11;
    box.clear(2,State::unavailable);box.stage(a);box.approve(1);
    if(box.read(1) || box.read(2)->ram.count || box.read(2)->state!=State::unavailable)return 12;
    const Time fps(30000,1001);
    if(!project(frame_time(300,fps),fps,10.,12.,100) ||
       project(frame_time(300,fps)+Time(1,300000),fps,10.,12.,100) ||
       project(Time(0),Time(25),.04,1,100) ||
       project(Time(0),Time(25),0.,1.,8193))return 13;
    std::cout<<rows<<" Lean/C++ coverage and half-open cases; pending, retiring, stale scope, exact grid and immutable metadata passed\n";
}
