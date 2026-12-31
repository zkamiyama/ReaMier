// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_drag.hpp"
#include "viewer_transform.hpp"
#include "viewer_requests.hpp"
#include "viewer_refresh.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace rv;
using namespace reamier;

static void transformHandles() {
    const View fit{960,540,1920,1080,1,0,0,0};
    const gizmo::Frame frame{{},identity_affine};
    const auto g=frame.project(fit);
    assert(g.shape==Guide::Shape::transform && g.points.size()==6);
    assert(g.points[0]==std::make_pair(480,270));
    assert(g.points[5].first==480 && g.points[5].second<100);
    for(size_t i=0;i<g.points.size();++i) {
        const auto [x,y]=g.points[i];
        assert(inside(0,fit.w,x) && inside(0,fit.h,y) && g.hit(x,y)==int(i));
    }
    // Retain the offset between pointer and marker even when a corner was
    // moved inward to keep it clickable at Fit.
    auto move=frame.edit(fit,0,{484,269},{509,259});
    assert(move && move->x==50 && move->y==-20 && move->sx==1 && move->degrees==0);
    for(int i=1;i<=4;++i) {
        auto corner=g.points[i];
        const auto resized=frame.edit(fit,i,corner,
            {corner.first+(i==1 || i==4?96:-96),corner.second+(i<=2?27:-27)});
        assert(resized && std::abs(resized->sx-.8)<1e-9 && std::abs(resized->sy-.9)<1e-9);
        assert(resized->x==0 && resized->y==0 && resized->degrees==0);
    }
    auto rotate=frame.edit(fit,5,g.points[5],{690,270});
    assert(rotate && std::abs(rotate->degrees-90)<1e-9);
    // Crossing atan2's branch cut must only add the short signed arc.
    rotate=frame.edit(fit,5,{280,271},{280,269});
    assert(rotate && rotate->degrees>0 && rotate->degrees<1);
    assert(!frame.edit(fit,5,g.points[5],g.points[0]));
    assert(!frame.edit(fit,6,{480,270},{491,279}));
    assert(!frame.edit(fit,0,{480,270},{-1,279}));
    const gizmo::Frame enormous{{16380,-16380,15.99,.02,0},identity_affine};
    move=enormous.edit(fit,0,{480,270},{550,240});
    assert(move && move->x==16384 && move->y==-16384);
    auto limit=enormous.edit(fit,3,{480,270},{550,240});
    assert(limit && limit->sx==16 && limit->sy==.01);

    // Non-square composition, a quarter-turn, non-uniform parent scale,
    // overscan and pan. Use local deltas, never window-axis percentages.
    const View view{1000,800,1000,500,1.5,40,-30,.25};
    const gizmo::Frame nested{{20,10,.2,.4,90},{0,-2,120,.5,0,60}};
    const auto p=nested.project(view);
    assert(p.points.size()==6 && p.points[0]==std::make_pair(640,440));
    assert(std::abs(p.points[3].first-440)<=1 && std::abs(p.points[3].second-390)<=1);
    move=nested.edit(view,0,{640,440},{660,430});
    assert(move && move->x==0 && move->y==0);
    auto scaled=nested.edit(view,3,{440,390},{480,380});
    assert(scaled && std::abs(scaled->sx-.16)<1e-9 && std::abs(scaled->sy-.48)<1e-9);
    rotate=nested.edit(view,5,{640,490},{440,440});
    assert(rotate && std::abs(rotate->degrees-180)<1e-9);
    const gizmo::Frame singular{{},{1,2,0,2,4,0}};
    assert(singular.project(fit).points.empty() && !singular.edit(fit,0,{480,270},{490,280}));
    auto invalid=frame;
    invalid.values.degrees=std::numeric_limits<double>::quiet_NaN();
    assert(invalid.project(fit).points.empty() && !invalid.edit(fit,5,{480,35},{580,35}));
}
int main() {
    transformHandles();
    using namespace scrub_policy;
    // A 60 Hz gesture uses one display beat per audio frame even
    // when a 59.94 Hz monitor reports a slightly longer period.
    for(auto refresh:{16'666'667ULL,16'683'350ULL}) {
        rv::RefreshGrid grid;
        for(unsigned i=0;i<120;++i) {
            const auto origin=1'000'000'000ULL+i*refresh;
            const auto at=grid.select(origin+refresh/2,16'666'667,origin,refresh,true);
            assert(at && (!i || at-grid.last==refresh));
            grid.last=at;
        }
        assert(!grid.select(1'000'000'000,16'666'667,1'000'000'000,refresh));
    }
    // An on-screen guide and a non-default viewport must allow a live preview.
    assert(interactive(true,true,true,true,false,false));
    assert(interactive(true,true,true,false,true,false));
    assert(interactive(true,true,true,false,false,true));
    assert(!interactive(true,true,false,true,true,true));
    assert(!interactive(false,true,true,false,true,false));
    assert(guide_action(true,true,true,false)==1);
    assert(guide_action(true,false,true,false)==2);
    assert(!guide_action(true,false,true,true));
    assert(!guide_action(true,false,false,false));
    // A changed input every UI tick used to revoke each completed frame.
    requests::Admission gate;
    requests::Stamp first{gate.epoch(),1,0,false};
    for(int i=0;i<60;i++)if(!defer_update(true,true,true))gate.invalidate();
    assert(gate.current(first) && !defer_update(false,true,true) && !defer_update(true,false,true));
    // Wheel messages at the refresh rate, with alternating 0.2 ms
    // arrival jitter. Taking two messages then none must not persist.
    {
        constexpr std::uint64_t period=16'666'667;
        std::uint64_t due=period,serial=0,last=0;
        drag::WheelCadence cadence;
        unsigned updates=0,shifts=0;
        while(due<=241*period) {
            while(serial<240 && (serial+1)*period+(serial%2?400'000:0)<=due+200'000)++serial;
            const auto delay=cadence.delay(serial,serial==last,period);
            if(delay) {
                assert(last==serial && delay<period);
                ++shifts;due+=delay;continue;
            }
            updates+=last!=serial;
            last=serial;
            due=advance(due,due,period);
        }
        std::cout<<"Jittered wheel updates: "<<updates<<", shifts: "<<shifts<<std::endl;
        assert(shifts==1 && updates>=239 && last==240);
        drag::WheelCadence stable;
        for(unsigned i=0;i<=240;++i)assert(!stable.delay(i,false,period));
        assert(!stable.delay(240,true,period));
    }
    auto slot=drag::binding("token x 0 1 0 1 y -1 1 0 1 vertex_6 -16 16 .3 .1 vertex_7 -16 16 .2 .2","token",1,2);
    assert(slot && (*slot)[0].key=="vertex_6");
    auto uv=std::make_pair(.3,.2);
    assert(drag::rebase(uv,*slot,"vertex_6",1.5) && std::abs(uv.first-.45)<1e-9 && uv.second==.2);
    assert(!drag::rebase(uv,*slot,"other",.8));
    assert(std::abs((*slot)[0].value(.4)-1)<1e-10);
    assert((*slot)[1].value(32)==16);
    assert(!drag::binding("token x 0 1 0 0 y 0 1 0 1","token",0,1));
    assert(!drag::binding("token x 0 1 0 1 y 0 1 0 1","obsolete",0,1));
    assert(!drag::binding("token x 0 1 0 1 x 0 1 0 1","token",0,1));
    assert(!drag::binding("token x 0 1 0 1 y 0 1 0 1 extra","token",0,1));
    assert(!drag::binding("token x 0 1 0 1 y 0 1 0 1","token",1,1));
    drag::Motion motion;
    motion.view={1920,1080,3840,2160,1,0,0,0};
    motion.kind=drag::Kind::pan;motion.start={300,250};
    motion.move(100,400);
    auto sample=motion.read();
    assert(sample.view.panX==-200 && sample.view.panY==150);
    motion.kind=drag::Kind::roi;
    motion.start={100,400};
    motion.move(20,300);
    sample=motion.read();
    assert(sample.x0==41 && sample.x1==202 && sample.y0==601 && sample.y1==802);
    motion.kind=drag::Kind::zoom;motion.zoom=2;
    assert(motion.read().view.zoom==2);
    motion.kind=drag::Kind::point;
    motion.local=identity_affine;motion.local[2]=384;
    motion.fields=*drag::binding("token a 0 1 0 1 b 0 1 0 1","token",0,1);
    motion.move(959,539);
    sample=motion.read();
    assert(std::abs(sample.x-(.6-.5/1920))<1e-9 && std::abs(sample.y-(.5-.5/1080))<1e-9);
    motion.move(-1,500);assert(!motion.read().valid);
    std::cout<<"Viewer: 60 pending updates, guide binding, coordinate mapping, pan, zoom and ROI passed\n";
}
