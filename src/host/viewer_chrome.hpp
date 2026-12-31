// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_meter.hpp"
#include <algorithm>
#include <array>
#include <iterator>
#include <string>
#include <string_view>

namespace rv::chrome {
enum class Icon { none, fit, store, wipe, difference, roi, picker, display, lock, overscan, more };
struct Control {char key; int group, width; Icon icon; const char* label; const char* help;};
inline constexpr Control controls[]={
    {'a',0,29,Icon::none,"A","View live frame (A)"},
    {'b',0,29,Icon::none,"B","View stored B, or capture if empty (B)"},
    {'v',0,29,Icon::store,"","Capture current frame to B (V); clear B with X"},
    {'w',0,29,Icon::wipe,"","Wipe compare A / B (W); drag in image to adjust"},
    {'d',0,29,Icon::difference,"","Difference compare A / B (D)"},
    {'c',1,55,Icon::none,"RGB","Cycle RGB / R / G / B / Alpha (C)"},
    {'o',1,76,Icon::display,"sRGB","Configure OCIO display and view (O); bypass with U"},
    {'e',1,59,Icon::none,"EV","Drag exposure in stops, or click to type (E)"},
    {'g',1,80,Icon::none,"Gamma","Drag gamma, or click to type (G)"},
    {'f',2,29,Icon::fit,"","Fit to Viewer (F); actual size with 1; wheel zoom; right drag pans"},
    {'s',2,29,Icon::overscan,"","Toggle overscan (S)"},
    {'r',2,29,Icon::roi,"","Toggle region of interest (R); drag to set region"},
    {'i',2,29,Icon::picker,"","Inspect pixel values (I); sample RGB with P"},
    {'l',2,29,Icon::lock,"","Lock Viewer to current composition (L)"},
    {0,3,31,Icon::more,"","More Viewer controls; click to cycle toolbar pages"}
};
inline constexpr int more=std::size(controls)-1;
struct Box {int x=0,y=0,w=0,h=0,id=-1;};
constexpr bool contains(int x,int y,const Box& b) {
    return x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h;
}
inline constexpr int toolbar_height=30;
inline constexpr int icon_logical_size=16;
using Scale=int; // percent
constexpr int scaled(int value,Scale scale) {return (value*scale+50)/100;}
struct Layout {
    std::array<Box,std::size(controls)> buttons{};
    int count=0,pages=1,page=0;
    constexpr int hit(int x,int y)const{
        for(int i=0;i<count;++i) if(contains(x,y,buttons[i]))return buttons[i].id;
        return -1;
    }
};
// One row, paged only when needed. Height never grows with width; every
// painted/hittable rectangle fits the viewport, including the pager.
constexpr Layout layout(int width,int height,Scale scale,int requested) {
    Layout out;
    const int pad=scaled(5,scale), gap=scaled(2,scale), groupGap=scaled(10,scale);
    const int nav=scaled(controls[more].width,scale);
    if(width<2*pad+nav+gap+scaled(24,scale) || height<=2*pad)return out;
    std::array<int,more> page{},position{},sizes{};
    int full=2*pad;
    for(int i=0;i<more;++i) {
        if(i)full+=controls[i].group!=controls[i-1].group?groupGap:gap;
        full+=scaled(controls[i].width,scale);
    }
    const bool paged=full>width;
    const int end=width-pad-(paged?nav+gap:0);
    int p=0,x=pad;
    for(int i=0;i<more;++i) {
        const int size=std::min(end-pad,scaled(controls[i].width,scale));
        if(x!=pad)x+=controls[i].group!=controls[i-1].group?groupGap:gap;
        if(x+size>end){++p;x=pad;}
        page[i]=p;position[i]=x;sizes[i]=size;
        x+=size;
    }
    out.pages=p+1;out.page=std::clamp(requested,0,p);
    for(int i=0;i<more;++i) if(page[i]==out.page)
        out.buttons[out.count++]={position[i],pad,sizes[i],height-2*pad,i};
    if(paged)out.buttons[out.count++]={width-pad-nav,pad,nav,height-2*pad,more};
    return out;
}
struct State {
    int mode=0,channel=0;
    bool stored=false,roi=false,inspect=false,overscan=false,locked=false,raw=false,ocio=false;
    std::string exposure="0",gamma="1",status,meta;
    bool issue=false,pin_status=false;
    int spinner=-1;
    meter::Reading playback;
};
inline std::string meterLabel(const meter::Reading& r,bool compact=false) {
    const std::string rate=r.tenths<0?"--":std::to_string(r.tenths/10)+"."+std::to_string(r.tenths%10);
    const auto drops=std::to_string(r.dropped);
    if(compact)return rate+" FPS"+(r.dropped?" !"+drops:"");
    return (r.stopped && r.tenths>=0?"Last ":"")+rate+" FPS   Drop "+drops;
}
inline constexpr bool active(char key,const State& s) {
    switch(key){
    case 'a':return s.mode==0;
    case 'b':return s.mode==1;
    case 'v':return s.stored;
    case 'w':return s.mode==2;
    case 'd':return s.mode==3;
    case 'c':return s.channel!=0;
    case 'o':return s.raw || s.ocio;
    case 's':return s.overscan;
    case 'r':return s.roi;
    case 'i':return s.inspect;
    case 'l':return s.locked;
    default:return false;
    }
}
inline std::string label(const Control& c,const State& s) {
    switch(c.key){
    case 'c':return std::array<const char*,5>{"RGB","R","G","B","Alpha"}[std::clamp(s.channel,0,4)];
    case 'o':return s.raw?"Raw":s.ocio?"OCIO":"sRGB";
    case 'e':return "EV "+s.exposure;
    case 'g':return "Gamma "+s.gamma;
    default:return c.label;
    }
}
// Rounded alpha coverage for opaque chrome, independent of canvas pixels.
constexpr unsigned coverage_channel(unsigned ink,unsigned background,unsigned alpha){
    return (ink*alpha+background*(255-alpha)+127)/255;
}
constexpr unsigned blend(unsigned ink,unsigned background,unsigned alpha){
    return (coverage_channel((ink>>16)&255,(background>>16)&255,alpha)<<16) |
           (coverage_channel((ink>>8)&255,(background>>8)&255,alpha)<<8) |
            coverage_channel(ink&255,background&255,alpha);
}
}
