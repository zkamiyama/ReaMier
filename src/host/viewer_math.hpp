// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>
#include <optional>
namespace rv {
using Pixel=std::array<float,4>;
enum class MediaNotice { picture, no_video_tracks, no_video_item, preparing, failed };
constexpr auto media_notice(bool tracks,bool picture,bool pending,bool failed) {
    return !tracks?MediaNotice::no_video_tracks:failed?MediaNotice::failed:
           pending?MediaNotice::preparing:picture?MediaNotice::picture:MediaNotice::no_video_item;
}
inline constexpr int viewer_toolbar_height=30;
constexpr bool dock_canvas_usable(int width,int client_height) {
    return width>0 && client_height>2*viewer_toolbar_height;
}
constexpr const char* media_message(MediaNotice notice) {
    switch(notice) {
    case MediaNotice::no_video_tracks: return "No Video tracks. Create a ReaMier Video track and place the MP4 on it.";
    case MediaNotice::no_video_item: return "No visible Video item at this time. Sound tracks use REAPER's Video Window.";
    case MediaNotice::preparing: return "Preparing Video media. The Viewer updates when preparation finishes.";
    case MediaNotice::failed: return "Video media unavailable. Run ReaMier: Show video preparation status.";
    default:return "";
    }
}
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
constexpr bool allow_sample(bool inspect,bool current,bool single,bool covered) {
    return inspect && current && single && covered;
}
inline std::optional<std::array<float,3>> sample_rgb(Pixel p) {
    if(!(p[3]>0) || !std::isfinite(p[3])) return {};
    std::array<float,3> rgb{};
    for(int i=0;i<3;++i) {
        rgb[i]=p[i]/p[3];
        if(!std::isfinite(rgb[i])) return {};
    }
    return rgb;
}
constexpr bool guide_edit(bool active,bool locked,bool playing,bool roi) {
    return active && !locked && !playing && !roi;
}
constexpr double handle_axis(double value,double scale,double shift) { return value*scale+shift; }
inline std::pair<double,double> map_handle(const std::array<double,6>& m,double x,double y,int w,int h) {
    const double u=(x-.5)*w,v=(y-.5)*h;
    return {.5+handle_axis(u,m[0],v*m[1]+m[2])/w,.5+handle_axis(v,m[4],u*m[3]+m[5])/h};
}
constexpr bool guide_slot(std::size_t n,std::size_t i) { return i<n && n<=64; }
struct Guide {
    std::vector<std::pair<int,int>> points;
    int hit(int x,int y) const {
        int best=-1,dist=99;
        for(std::size_t i=0;guide_slot(points.size(),i);++i) {
            const auto [px,py]=points[i];
            const int dx=x-px,dy=y-py;
            if(std::abs(dx)>7 || std::abs(dy)>7) continue;
            const int d=dx*dx+dy*dy;
            if(d<dist) { best=int(i); dist=d; }
        }
        return best;
    }
    template<class F> void paint(int w,int h,F rect) const {
        for(auto [x,y]:points) {
            if(!inside(0,w,x) || !inside(0,h,y)) continue;
            rect(std::max(0,x-5),std::max(0,y-5),std::min(w,x+6),std::min(h,y+6));
        }
    }
};
struct View {
    int w,h,iw,ih;
    double zoom,panX,panY,overscan;
    double scale()const{return zoom*std::min(double(w)/iw,double(h)/ih)/(1+2*overscan);}
    std::pair<double,double> normalized(int x,int y)const {
        return {.5+(x+.5-w*.5-panX)/(scale()*iw),.5+(y+.5-h*.5-panY)/(scale()*ih)};
    }
    std::pair<int,int> screen(double x,double y)const {
        return {int(std::floor(std::clamp(w*.5+panX+(x-.5)*scale()*iw,-1e9,1e9))),
                int(std::floor(std::clamp(h*.5+panY+(y-.5)*scale()*ih,-1e9,1e9)))};
    }
    std::pair<int,int> source(int x,int y)const{
        auto s=scale();
        auto coord=[](double v){return int(std::floor(std::clamp(v,-1e9,1e9)));};
        return {coord((x+.5-w*.5-panX)/s+iw*.5),coord((y+.5-h*.5-panY)/s+ih*.5)};
    }
};
}
