// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_math.hpp"

namespace rv::viewport {
// Match viewer_viewport.slang. The grid lives in display space, so neither
// zoom nor exposure can change its pitch or shade. RGB is premultiplied.
constexpr unsigned backdrop(bool checker,int x,int y) {
    if(!checker)return 0;
    return (x/8+y/8)%2==0?96u:144u;
}
constexpr unsigned over(unsigned premult,unsigned alpha,unsigned background) {
    return std::min(255u,premult+((255u-alpha)*background+127u)/255u);
}
inline unsigned composite(unsigned rgb,float alpha,bool checker,int x,int y) {
    if(!checker || alpha>=1.f)return rgb;
    const auto background=backdrop(checker,x,y);
    if(!(alpha>0.f))return background*0x010101u;
    const auto a=unsigned(alpha*255.f+.5f);
    return (over(rgb>>16,a,background)<<16) | (over((rgb>>8)&255,a,background)<<8) |
           over(rgb&255,a,background);
}
constexpr bool in_axis(int coordinate,int extent,bool roi,int first,int after) {
    return inside(0,extent,coordinate) && (!roi || inside(first,after,coordinate));
}
constexpr bool visible(int u,int v,int w,int h,bool roi,int x0,int y0,int x1,int y1) {
    return in_axis(u,w,roi,x0,x1) && in_axis(v,h,roi,y0,y1);
}

// The transform separates by axis. Exact host-side pixel-center rounding
// costs w+h samples, avoiding both a readback and fractional crop drift at
// high magnification. The GPU treats -1 on either axis as background.
inline void indices(int* map,const View& view,bool roi,int x0,int y0,int x1,int y1,
                    int step=1,int renderStep=1) {
    for(int x=0;x<view.w;++x) {
        const int u=view.source(x,0).first;
        map[x]=in_axis(u,view.iw,roi,x0,x1)?preview_sample(u,view.iw,step,renderStep):-1;
    }
    for(int y=0;y<view.h;++y) {
        const int v=view.source(0,y).second;
        map[view.w+y]=in_axis(v,view.ih,roi,y0,y1)?preview_sample(v,view.ih,step,renderStep):-1;
    }
}
}
