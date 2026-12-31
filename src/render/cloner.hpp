// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace reamier::detail {
// Precondition: 0 <= first < total, step > 0.
constexpr int clone_batch_end(int first,int step,int total) {
    return first+std::min(step,total-first);
}

// Send a conservative neighborhood of potential source hits, not every
// off-screen copy. The shader centers this neighborhood on each output pixel.
// The extra indices cover the half-index center and FP32 index rounding.
inline int clone_span(int n,double spacing,double diameter) {
    if(!spacing)return n;
    return int(std::min(double(n),std::ceil(diameter/std::abs(spacing))+4.));
}

// Use only the spatial pass's otherwise unused color.xyzw and parameter
// range.zw. No per-instance allocations or persistent parameter changes.
template<class Kernel,class Dispatch>
void clone_batches(Kernel& k,int height,Dispatch dispatch,int supportX=0,int supportY=0) {
    if(k.values.size()!=11 || !(k.scalar(1)>=1 && k.scalar(1)<=16777216) ||
       !(k.scalar(4)>=1 && k.scalar(4)<=16777216))
        throw std::invalid_argument("Invalid Cloner parameter span");
    const int mode=int(k.scalar(0)),count=int(k.scalar(1));
    const int cols=std::min(count,int(k.scalar(4))),rows=(count+cols-1)/cols;
    const double w=k.canvas[0],h=height,scale=k.scalar(8);
    const double dx=k.scalar(2)*w,dy=k.scalar(3)*h;
    const bool spin=k.scalar(7)!=0;
    const double xSize=supportX?supportX:w+1,ySize=supportY?supportY:h+1;
    const double diameter=std::hypot(xSize,ySize);
    const double sx=scale*(spin?diameter:xSize),sy=scale*(spin?diameter:ySize);
    const bool stacked=!spin && (mode==1 ? k.scalar(10)==0 :
        mode==2 ? (!dx || cols==1) && (!dy || rows==1) : !dx && !dy);
    int nx=1,ny=1;
    bool vertical=false;
    if(!stacked && k.scalar(9)!=0) {
        if(mode==2) {
            nx=clone_span(cols,dx,sx);
            ny=clone_span(rows,dy,sy);
        } else if(mode==1) nx=count;
        else {
            const int x=clone_span(count,dx,sx),y=clone_span(count,dy,sy);
            vertical=y<x;
            nx=std::min(x,y);
        }
    }
    k.color[0]=float(nx); k.color[1]=float(ny);
    k.color[2]=vertical?1.f:0.f; k.color[3]=stacked?float(count):1.f;
    // A chunk bounds work between cancellation points, not the copy count.
    // FP32 exact integer inputs imply nx*ny <= count + cols - 1 < 2^25.
    const int total=nx*ny;
    const int step=std::clamp(int((1<<25)/(w*k.canvas[1])),1,1024);
    const int passes=(total+step-1)/step;
    for(int first=0,remaining=passes;first<total;--remaining) {
        k.parameter_span[2]=first;
        first=clone_batch_end(first,step,total);
        k.parameter_span[3]=first;
        dispatch(remaining);
    }
}
}
