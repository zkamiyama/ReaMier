// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_viewport.hpp"
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace rv;
int main() {
    // Independent pixel oracle, including odd aspect ratios, subpixel edges,
    // several partially visible texels, a single texel and empty selections.
    for(double zoom:{.02,.75,1.,1.25,3.75,64.})
    for(double pan:{-4096.,-11.,0.,6.,4096.})
    for(double overscan:{0.,.15})
    for(int crop=0;crop<5;++crop) {
        View view{131,79,93,47,zoom,pan,-pan/2,overscan};
        const int x0=crop==1?15:46, y0=crop==1?3:23;
        const int x1=crop==1?93:crop==2?47:crop==3?46:44, y1=crop==1?41:24;
        std::vector<int> map(view.w+view.h);
        viewport::indices(map.data(),view,crop!=0,x0,y0,x1,y1);
        for(int y=0;y<view.h;++y)for(int x=0;x<view.w;++x) {
            auto [u,v]=view.source(x,y);
            const bool shown=u>=0 && u<view.iw && v>=0 && v<view.ih &&
                (!crop || (u>=x0 && u<x1 && v>=y0 && v<y1));
            int sx=map[x],sy=map[view.w+y];
            if((sx>=0 && sy>=0)!=shown || (shown && (sx!=u || sy!=v)) ||
               viewport::visible(u,v,view.iw,view.ih,crop!=0,x0,y0,x1,y1)!=shown)
                throw std::runtime_error("Viewport mapping differs from source pixel");
        }
    }
    std::cout<<"Viewport pan, zoom, overscan and half-open ROI pixel maps passed\n";
}
