// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <initializer_list>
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
    {'e',1,59,Icon::none,"EV","Viewer exposure in stops (E)"},
    {'g',1,80,Icon::none,"Gamma","Viewer gamma (G)"},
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
    bool issue=false;
};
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
// Original 16x16 vector artwork. Using line drawing keeps icons sharp at
// different DPI without fetching assets or touching the canvas image.
template<class Line> void glyph(Icon icon,Line&& line) {
    auto shape=[&](std::initializer_list<int> xy){
        auto p=xy.begin();
        int x=*p++,y=*p++;
        while(p!=xy.end()){int nx=*p++,ny=*p++;line(x,y,nx,ny);x=nx;y=ny;}
    };
    switch(icon){
    case Icon::fit:
        shape({1,5,1,1,5,1});shape({11,1,15,1,15,5});
        shape({1,11,1,15,5,15});shape({11,15,15,15,15,11});
        shape({4,5,12,5,12,11,4,11,4,5});break;
    case Icon::store:
        shape({4,1,14,1,14,11});shape({2,4,11,4,11,14,2,14,2,4});
        shape({5,9,8,9});shape({6,7,6,11});break;
    case Icon::wipe:
        shape({1,3,15,3,15,13,1,13,1,3});shape({8,1,8,15});
        shape({3,6,6,6});shape({3,8,6,8});shape({3,10,6,10});break;
    case Icon::difference:
        shape({1,12,7,2,7,12,1,12});shape({9,6,15,6});shape({9,10,15,10});break;
    case Icon::roi:
        shape({1,5,1,1,5,1});shape({11,1,15,1,15,5});
        shape({1,11,1,15,5,15});shape({11,15,15,15,15,11});
        shape({6,8,10,8});shape({8,6,8,10});break;
    case Icon::picker:
        shape({2,14,3,10,10,3,13,6,6,13,2,14});shape({8,4,12,8});
        shape({10,3,12,1,15,4,13,6});break;
    case Icon::display:
        shape({1,2,15,2,15,11,1,11,1,2});shape({8,11,8,14});shape({5,14,11,14});break;
    case Icon::lock:
        shape({3,7,13,7,13,15,3,15,3,7});
        shape({5,7,5,3,7,1,9,1,11,3,11,7});shape({8,10,8,12});break;
    case Icon::overscan:
        shape({4,4,12,4,12,12,4,12,4,4});
        shape({1,4,1,1,4,1});shape({12,1,15,1,15,4});
        shape({1,12,1,15,4,15});shape({12,15,15,15,15,12});break;
    case Icon::more:
        for(int x:{3,8,13})shape({x,8,x+1,8});
        break;
    case Icon::none:break;
    }
}
}
