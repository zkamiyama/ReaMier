// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_math.hpp"

namespace rv::viewport {
constexpr bool in_axis(int coordinate,int extent,bool roi,int first,int after) {
    return inside(0,extent,coordinate) && (!roi || inside(first,after,coordinate));
}
constexpr bool visible(int u,int v,int w,int h,bool roi,int x0,int y0,int x1,int y1) {
    return in_axis(u,w,roi,x0,x1) && in_axis(v,h,roi,y0,y1);
}

// The transform separates by axis. Exact host-side pixel-center rounding
// costs w+h samples, avoiding both a readback and fractional crop drift at
// high magnification. The GPU treats -1 on either axis as background.
inline void indices(int* map,const View& view,bool roi,int x0,int y0,int x1,int y1) {
    for(int x=0;x<view.w;++x) {
        const int u=view.source(x,0).first;
        map[x]=in_axis(u,view.iw,roi,x0,x1)?u:-1;
    }
    for(int y=0;y<view.h;++y) {
        const int v=view.source(0,y).second;
        map[view.w+y]=in_axis(v,view.ih,roi,y0,y1)?v:-1;
    }
}
}
