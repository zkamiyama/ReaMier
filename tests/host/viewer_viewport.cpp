// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_viewport.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
using namespace rv;
static void check_transparency() {
    // The GPU presents short strips. Cells keep their phase across a strip
    // boundary, and always use canvas coordinates independent of zoom.
    for(int y:{0,7,8,15,16,1023,1024,1025})
    for(int x=0;x<24;++x) {
        const unsigned shade=(x%16<8)==(y%16<8)?96u:144u;
        if(viewport::backdrop(false,x,y)!=0 || viewport::backdrop(true,x,y)!=shade)
            throw std::runtime_error("Incorrect transparency cell");
    }
    for(unsigned shade:{0u,96u,144u})
    for(unsigned a=0;a<=255;++a)
    for(unsigned c=0;c<=a;++c) {
        const auto expected=unsigned(std::lround(c+shade*(1.-a/255.)));
        if(viewport::over(c,a,shade)!=expected)
            throw std::runtime_error("Premultiplied byte changed during presentation");
    }
    if(viewport::composite(0x804020,.5f,true,8,0)!=0xc88868 ||
       viewport::composite(0x804020,.5f,false,8,0)!=0x804020 ||
       viewport::composite(0,0.f,true,0,0)!=0x606060 ||
       viewport::composite(0xff4010,1.f,true,0,0)!=0xff4010)
        throw std::runtime_error("Incorrect checker RGB");
}
int main() {
    check_transparency();
    // Compare the neutral shortcut with the original display path. Keep
    // nonfinite input black even when +infinity would clamp to white.
    for(float gamma:{.5f,1.f,1.01f,2.2f}) {
        for(int i=-1;i<=65536;++i) {
            const float x=i/65535.f;
            if(grade(x,gamma)!=std::pow(std::clamp(x,0.f,1.f),1.f/gamma))
                throw std::runtime_error("Display grade changed");
        }
        if(grade(std::numeric_limits<float>::infinity(),gamma)!=0.f ||
           grade(std::numeric_limits<float>::quiet_NaN(),gamma)!=0.f)
            throw std::runtime_error("Nonfinite display grade");
    }
    for(int step=1;step<=4;++step) {
        const View view{17,13,17,13,1,0,0,0};
        int indices[30];
        viewport::indices(indices,view,true,1,0,17,13,step,step);
        for(int x=0;x<17;++x)if(indices[x]!=(x==0?-1:x/step))
            throw std::runtime_error("Reduced preview changed ROI alignment");
        viewport::indices(indices,view,false,0,0,0,0,step,1);
        if(indices[16]!=16 || indices[29]!=12 || indices[0]!=step/2)
            throw std::runtime_error("Preview sampling past last pixel");
    }
    // Independent pixel oracle, including odd aspect ratios, subpixel edges,
    // several partially visible texels, a single texel and empty selections.
    for(double zoom:{.02,.75,1.,1.25,3.75,64.})
    for(double pan:{-4096.,-11.,0.,6.,4096.})
    for(double overscan:{0.,.15})
    for(int step:{1,2,3,4})for(int renderStep:{1,step})
    for(int crop=0;crop<5;++crop) {
        View view{131,79,93,47,zoom,pan,-pan/2,overscan};
        const int x0=crop==1?15:46, y0=crop==1?3:23;
        const int x1=crop==1?93:crop==2?47:crop==3?46:44, y1=crop==1?41:24;
        std::vector<int> map(view.w+view.h);
        viewport::indices(map.data(),view,crop!=0,x0,y0,x1,y1,step,renderStep);
        for(int y=0;y<view.h;++y)for(int x=0;x<view.w;++x) {
            auto [u,v]=view.source(x,y);
            const bool shown=u>=0 && u<view.iw && v>=0 && v<view.ih &&
                (!crop || (u>=x0 && u<x1 && v>=y0 && v<y1));
            int sx=map[x],sy=map[view.w+y];
            if((sx>=0 && sy>=0)!=shown ||
               (shown && (sx!=preview_sample(u,view.iw,step,renderStep) ||
                          sy!=preview_sample(v,view.ih,step,renderStep))) ||
               viewport::visible(u,v,view.iw,view.ih,crop!=0,x0,y0,x1,y1)!=shown)
                throw std::runtime_error("Viewport mapping differs from source pixel");
        }
    }
    std::cout<<"Viewport pan, zoom, overscan and half-open ROI pixel maps passed\n";
}
