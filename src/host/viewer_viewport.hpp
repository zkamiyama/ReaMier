// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_math.hpp"
#include <cstdint>

namespace rv::viewport {
constexpr bool post_display_route(bool enabled,bool geometry,bool compatible,bool interaction) noexcept {
    return enabled && geometry && compatible && !interaction;
}
constexpr bool supported_factor(int factor) noexcept {
    return factor==1 || factor==2 || factor==4;
}
struct Segment { int src0=0,src1=0,dst0=0,dst1=0; };
struct Axis {
    std::array<Segment,3> segments{};
    unsigned count=0;
};
struct Rect { Segment x,y; };
struct Plan {
    int source_w=0,source_h=0,viewport_w=0,viewport_h=0;
    std::array<Rect,9> regions{};
    unsigned count=0; // Empty plan means fully outside the canvas (matte only).
    bool fits(int iw,int ih,int w,int h) const noexcept {
        if(iw!=source_w || ih!=source_h || w!=viewport_w || h!=viewport_h ||
           count>regions.size())return false;
        const auto fits_axis=[](const Segment& s,int source,int target){
            return s.src0>=0 && s.src0<s.src1 && s.src1<=source &&
                s.dst0>=0 && s.dst0<s.dst1 && s.dst1<=target;
        };
        for(unsigned i=0;i<count;++i){
            const auto& r=regions[i];
            if(!fits_axis(r.x,iw,w) || !fits_axis(r.y,ih,h))return false;
            for(unsigned j=0;j<i;++j){
                const auto& p=regions[j];
                if(std::max(p.x.dst0,r.x.dst0)<std::min(p.x.dst1,r.x.dst1) &&
                   std::max(p.y.dst0,r.y.dst0)<std::min(p.y.dst1,r.y.dst1))return false;
            }
        }
        return true;
    }
};
// Every center maps to a sub-texel offset away from a nearest-neighbor
// decision boundary. An edge fragment scales one source texel to 1..3
// destination pixels, never snaps fractional clipping across source texels.
constexpr int sample(const Segment& s,int pixel) noexcept {
    return s.src0+(2*(pixel-s.dst0)+1)*(s.src1-s.src0)/(2*(s.dst1-s.dst0));
}
template<class Reference> std::optional<Axis> axis(int canvas,int image,int factor,double pan,Reference ref) {
    constexpr int max_axis=16384;
    if(!supported_factor(factor) || canvas<1 || image<1 || canvas>max_axis ||
       image>max_axis || !std::isfinite(pan) || std::abs(pan)>65536) return {};
    const int origin=int(std::ceil(.5*(canvas-image*factor-1)+pan));
    const int start=std::clamp(origin,0,canvas), end=std::clamp(origin+factor*image,0,canvas);
    Axis out;
    for(int at=start;at<end;){
        const int offset=at-origin;
        const int partial=offset%factor;
        const int whole_end=end-(end-origin)%factor;
        const int next=partial?std::min(end,at+factor-partial):whole_end>at?whole_end:end;
        if(out.count>=out.segments.size())return {};
        out.segments[out.count++]={offset/factor,(next-1-origin)/factor+1,at,next};
        at=next;
    }
    // Prove equivalent selection for this concrete viewport, not merely
    // nearly equal floating geometry. Fractional zoom and any rounding case
    // that changes coverage or texels stay on the legacy CPU-display route.
    unsigned region=0;
    for(int p=0;p<canvas;++p){
        while(region<out.count && p>=out.segments[region].dst1)++region;
        const int want=ref(p);
        const bool used=region<out.count && p>=out.segments[region].dst0;
        if(used!=inside(0,image,want) || (used && sample(out.segments[region],p)!=want))
            return {};
    }
    return out;
}
inline std::optional<Plan> make(View view) {
    if(view.w<=0 || view.h<=0 || view.iw<=0 || view.ih<=0 ||
       !std::isfinite(view.zoom) || !std::isfinite(view.overscan) ||
       !std::isfinite(view.panX) || !std::isfinite(view.panY))return {};
    const double safe=view.scale();
    if(!std::isfinite(safe) || safe<.999999999 || safe>4.000000001)return {};
    const int factor=int(std::round(safe));
    if(!supported_factor(factor) || std::abs(safe-factor)>1e-9)return {};
    const auto x=axis(view.w,view.iw,factor,view.panX,[&](int p){return view.source(p,0).first;});
    const auto y=axis(view.h,view.ih,factor,view.panY,[&](int p){return view.source(0,p).second;});
    if(!x || !y)return {};
    Plan out{view.iw,view.ih,view.w,view.h};
    for(unsigned iy=0;iy<y->count;++iy)
        for(unsigned ix=0;ix<x->count;++ix)
            out.regions[out.count++]={x->segments[ix],y->segments[iy]};
    return out;
}
}
