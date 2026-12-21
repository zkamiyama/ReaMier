// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "spatial_footprint.hpp"
#include <cmath>
#include <vector>
#include <utility>
namespace reamier::detail {
// Scalar reference for tests only. Production uses the shared Slang passes.
// Each request names an exact frame offset in the same, strictly shorter
// prefix. Hold alone requests an absolute clip-relative frame. No mutable
// history survives a seek or a snapshot change.
template<class Image,class Fetch>
void temporal_pixels(Image& now,PointId id,const std::vector<float>& a,Fetch fetch) {
    using P=typename std::decay_t<decltype(now.pixels)>::value_type;
    const int w=now.width,h=now.height,step=int(a[0]);
    const float mix=a[1];
    if(!mix) return;
    auto result=now.pixels;
    const auto& src=now.pixels;
    auto lerp=[](P x,P y,float t)->P {
        if(t==1) return y;
        return {x.x+(y.x-x.x)*t,x.y+(y.y-x.y)*t,x.z+(y.z-x.z)*t,x.w+(y.w-x.w)*t};
    };
    auto luma=[](P x){return .2126f*x.x+.7152f*x.y+.0722f*x.z;};
    auto at=[&](const auto& pixels,int x,int y){
        return pixels[std::clamp(y,0,h-1)*w+std::clamp(x,0,w-1)];
    };
    auto sample=[&](const auto& pixels,float x,float y){
        int u=int(std::floor(x)),v=int(std::floor(y));
        return lerp(lerp(at(pixels,u,v),at(pixels,u+1,v),x-u),
                    lerp(at(pixels,u,v+1),at(pixels,u+1,v+1),x-u),y-v);
    };
    if(id==PointId::time_displacement || id==PointId::rolling_shutter) {
        int span=int(a[2]);
        std::vector<std::vector<int>> groups(span+1);
        for(int i=0;i<w*h;++i) {
            float q=id==PointId::rolling_shutter ? float(i/w)/std::max(h-1,1) : luma(src[i]);
            groups[int(std::round(std::clamp(q,0.f,1.f)*span))].push_back(i);
        }
        for(int j=1;j<=span;++j) if(!groups[j].empty()) {
            auto old=fetch(-step*j);
            for(int i:groups[j]) result[i]=old->pixels[i];
        }
    } else if(id==PointId::echo || id==PointId::motion_trail || id==PointId::accumulation) {
        int count=int(a[id==PointId::echo?3:2]);
        const int base=id==PointId::echo?4:3;
        const bool custom=int(a.size())>base;
        if(custom) count=int(a.size())-base;
        float total=1,weight=1;
        for(int j=1;j<=count;++j) {
            if(custom) weight=a[base+j-1];
            else if(id==PointId::echo) weight*=a[2];
            if(!weight) continue;
            auto old=fetch(-j*step);
            total+=weight;
            for(int i=0;i<w*h;++i) {
                P q=old->pixels[i];
                if(id==PointId::motion_trail){
                    auto& v=result[i];
                    float k=(1-v.w)*(custom ? weight : 1-float(j)/(count+1));
                    v={v.x+k*q.x,v.y+k*q.y,v.z+k*q.z,v.w+k*q.w};
                } else result[i]=lerp(result[i],q,weight/total);
            }
        }
    } else {
        bool hold=id==PointId::frame_hold;
        auto ref=fetch(hold?int(a[2]):id==PointId::flow_interpolation?step:-step);
        const auto& old=ref->pixels;
        if(hold) result=old;
        else if(id==PointId::temporal_median || id==PointId::temporal_denoise) {
            auto future=fetch(step);
            auto med=[](float x,float y,float z){return std::clamp(z,std::min(x,y),std::max(x,y));};
            for(int i=0;i<w*h;++i) {
                P v=src[i],u=old[i],q=future->pixels[i];
                if(id==PointId::temporal_median)
                    result[i]={med(v.x,u.x,q.x),med(v.y,u.y,q.y),med(v.z,u.z,q.z),med(v.w,u.w,q.w)};
                else {
                    auto weight=[&](P x){float d=(luma(x)-luma(v))/a[2];return std::exp(-.5f*d*d);};
                    float x=weight(u),y=weight(q);
                    result[i]=lerp(lerp(v,u,x/(1+x)),q,y/(1+x+y));
                }
            }
        } else if(id==PointId::frame_difference || id==PointId::temporal_luma_key) {
            for(int i=0;i<w*h;++i) {
                P x=src[i],y=old[i];
                if(id==PointId::frame_difference)
                    result[i]={std::abs(x.x-y.x),std::abs(x.y-y.y),std::abs(x.z-y.z),std::max(x.w,y.w)};
                else if(std::abs(luma(x)-luma(y))<=a[2]) result[i]={0,0,0,0};
            }
        } else {
            // Integer SAD block matching. Prefer the smallest displacement on
            // ties so a flat patch never introduces spurious camera motion.
            const int r=int(a[2]),block=8;
            float amount=a[3];
            std::vector<int> xs,ys;
            for(int y=0;y<h;y+=block) for(int x=0;x<w;x+=block) {
                float best=INFINITY;
                int dx=0,dy=0;
                for(int v=-r;v<=r;++v) for(int u=-r;u<=r;++u) {
                    float score=0;
                    for(int j=y;j<std::min(y+block,h);j+=2)
                        for(int i=x;i<std::min(x+block,w);i+=2)
                            score+=std::abs(luma(src[j*w+i])-luma(at(old,i+u,j+v)));
                    if(score<best || (score==best && u*u+v*v<dx*dx+dy*dy)) {
                        best=score; dx=u; dy=v;
                    }
                }
                xs.push_back(dx); ys.push_back(dy);
            }
            const int nx=(w+7)/8,ny=(h+7)/8;
            const bool fit=id==PointId::stabilization && a.size()>4 && a[4]!=0 && xs.size()>1;
            double tx=0,ty=0,scale=0,rotation=0;
            if(fit) {
                double norm=0;
                for(int j=0;j<nx*ny;++j) {
                    double x=8*(j%nx)-4*(nx-1),y=8*(j/nx)-4*(ny-1);
                    norm+=x*x+y*y;
                    tx+=xs[j]; ty+=ys[j];
                    scale+=x*xs[j]+y*ys[j];
                    rotation+=x*ys[j]-y*xs[j];
                }
                tx/=xs.size(); ty/=ys.size(); scale/=norm; rotation/=norm;
            } else if(id==PointId::stabilization) {
                std::sort(xs.begin(),xs.end()); std::sort(ys.begin(),ys.end());
            }
            for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
                int i=y*w+x;
                auto k=id==PointId::stabilization ? xs.size()/2 : std::size_t(y/block*((w+block-1)/block)+x/block);
                float dx=float(xs[k]),dy=float(ys[k]);
                if(fit) {
                    double u=x+.5-4*nx,v=y+.5-4*ny;
                    dx=float(tx+scale*u-rotation*v);
                    dy=float(ty+scale*v+rotation*u);
                }
                if(id==PointId::flow_interpolation)
                    result[i]=lerp(sample(src,x-amount*dx,y-amount*dy),
                                   sample(old,x+(1-amount)*dx,y+(1-amount)*dy),amount);
                else if(id==PointId::stabilization) result[i]=sample(src,x-amount*dx,y-amount*dy);
                else if(id==PointId::optical_distortion) result[i]=sample(src,x+amount*dx,y+amount*dy);
                else {
                    int taps=1+int(std::ceil(amount*std::hypot(dx,dy)));
                    for(int j=1;j<taps;++j) {
                        float t=float(j)/(taps-1);
                        float shift=amount*(id==PointId::motion_smear?t:t-.5f);
                        result[i]=lerp(result[i],sample(src,x+dx*shift,y+dy*shift),1.f/(j+1));
                    }
                }
            }
        }
    }
    for(std::size_t i=0;i<src.size();++i) result[i]=lerp(src[i],result[i],mix);
    now.pixels.swap(result);
}
}
