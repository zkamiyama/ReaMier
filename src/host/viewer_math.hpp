// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
namespace rv {
using Pixel=std::array<float,4>;
constexpr bool inside(int a,int b,int x){return a<=x && x<b;}
constexpr int side(int mode,int x,int cut){
    return mode==3?2:(mode==1 || (mode==2 && x>=cut)?1:0);
}
constexpr bool direct(bool rgb,bool single,bool neutral,bool inspect){
    return rgb && single && neutral && !inspect;
}
inline Pixel select(int choice,Pixel a,Pixel b){
    if(choice==1) return b;
    if(choice==2) for(int i=0;i<4;++i) a[i]=std::abs(a[i]-b[i]);
    return a;
}
inline Pixel channel(Pixel p,int c){
    if(c) p[0]=p[1]=p[2]=p[c-1];
    return p;
}
inline float grade(float x,float gamma){
    return std::isfinite(x)?std::pow(std::clamp(x,0.f,1.f),1.f/gamma):0.f;
}
struct View {
    int w,h,iw,ih;
    double zoom,panX,panY,overscan;
    double scale()const{return zoom*std::min(double(w)/iw,double(h)/ih)/(1+2*overscan);}
    std::pair<int,int> source(int x,int y)const{
        auto s=scale();
        auto coord=[](double v){return int(std::floor(std::clamp(v,-1e9,1e9)));};
        return {coord((x+.5-w*.5-panX)/s+iw*.5),coord((y+.5-h*.5-panY)/s+ih*.5)};
    }
};
}
