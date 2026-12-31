// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace reamier::detail {
// Keep each authored control a single integer. Only the internal Slang
// stream is FP32: two exact numeric words retain every signed index bit.
constexpr int clone_low(int n) {return n%65536;}
constexpr int clone_high(int n) {return n/65536;}
constexpr int clone_index(float low,float high) {
    if(!(low>=0 && low<=65535 && high>=0 && high<=32767) ||
       int(low)!=low || int(high)!=high)
        throw std::invalid_argument("Invalid Cloner index");
    return int(low)+65536*int(high);
}

// Precondition: 0 <= first < total, step > 0.
constexpr int clone_batch_end(int first,int step,int total) {
    return first+std::min(step,total-first);
}

// Send a conservative neighborhood of potential source hits, not every
// off-screen copy. The shader centers it on each output pixel. Include
// the half-index center and FP32 spacing error even for subpixel steps.
inline int clone_span(int n,double spacing,double diameter,double frame) {
    if(!spacing)return n;
    const double stride=std::abs(spacing);
    const double margin=std::min(double(n),frame/stride)*1.e-6;
    return int(std::min(double(n),std::ceil(diameter/stride+margin)+4.));
}

// The Cloner doesn't sample a clock, so its two integer source_size slots
// carry candidate spans. No per-instance allocation or serialized changes.
template<class Kernel,class Dispatch>
void clone_batches(Kernel& k,int height,Dispatch dispatch,int supportX=0,int supportY=0) {
    if(k.values.size()!=13)throw std::invalid_argument("Invalid Cloner parameter span");
    const int mode=int(k.scalar(0)),count=clone_index(k.scalar(1),k.scalar(11));
    const int cols=std::min(count,clone_index(k.scalar(4),k.scalar(12)));
    if(cols<1)throw std::invalid_argument("Invalid Cloner count");
    const int rows=1+(count-1)/cols;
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
            nx=clone_span(cols,dx,sx,w+h);
            ny=clone_span(rows,dy,sy,w+h);
        } else if(mode==1) nx=count;
        else {
            const int x=clone_span(count,dx,sx,w+h),y=clone_span(count,dy,sy,w+h);
            vertical=y<x;
            nx=std::min(x,y);
        }
    }
    k.source_size[0]=nx; k.source_size[1]=ny;
    k.color[2]=vertical?1.f:0.f; k.color[3]=stacked?1.f:0.f;
    // Every candidate j maps to an index >= j. Omit any excess cells
    // in the last grid row, even when a rectangular span exceeds INT_MAX.
    const int total=int(std::min<long long>(count,1LL*nx*ny));
    const int step=std::clamp(int((1<<25)/(w*k.canvas[1])),1,1024);
    const int passes=1+(total-1)/step;
    for(int first=0,remaining=passes;first<total;--remaining) {
        k.parameter_span[2]=first;
        first=clone_batch_end(first,step,total);
        k.parameter_span[3]=first;
        dispatch(remaining);
    }
}
}
