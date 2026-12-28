// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/render/temporal.hpp"
#include <cassert>
#include <memory>
struct P { float x,y,z,w; };
using namespace reamier;
struct Image { int width=5,height=3; std::vector<P> pixels=std::vector<P>(15); };
int main() {
    assert(detail::stabilization_pass(true,1)==2 && detail::stabilization_pass(true,2)==3);
    assert(point_effect("reamier.stabilization")->count==5);
    auto prev=std::make_shared<Image>(),next=std::make_shared<Image>();
    prev->pixels[6]={1,0,0,1};
    next->pixels[8]={1,0,0,1};
    Image now;
    now.pixels[7]={1,0,0,1};
    auto render=[&](PointId id,std::vector<float> args){
        auto out=now;
        detail::temporal_pixels(out,id,args,[&](int offset){
            assert(offset!=0 || id==PointId::frame_hold);
            return offset<0?prev:next;
        });
        return out.pixels;
    };
    auto diff=render(PointId::frame_difference,{1,1});
    assert(diff[6].x==1 && diff[7].x==1 && diff[0].x==0);
    auto echo=render(PointId::echo,{1,1,.5f,1});
    assert(std::abs(echo[6].x-1.f/3)<1e-5 && std::abs(echo[7].x-2.f/3)<1e-5);
    assert(render(PointId::temporal_median,{1,1})[7].x==0);
    assert(render(PointId::accumulation,{1,1,1})[6].x==.5f);
    assert(point_effect("reamier.frame_hold")->count==2);
    assert(render(PointId::frame_hold,{1,1})[8].x==1);
    for(const auto& s:point_effects) if(detail::temporal_effect(s.id)) {
        std::vector<float> args;
        for(int i=0;i<s.count;++i) args.push_back(float(s.parameters[i].initial));
        auto a=render(s.id,args),b=render(s.id,args);
        for(int i=0;i<15;++i) assert(std::isfinite(a[i].x) && a[i].x==b[i].x);
        args[1]=0;
        auto off=render(s.id,args);
        for(int i=0;i<15;++i) assert(off[i].x==now.pixels[i].x);
    }
}
