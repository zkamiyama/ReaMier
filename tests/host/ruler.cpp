// SPDX-License-Identifier: GPL-3.0-or-later
#include "ruler_coverage.hpp"
#include "ui_scale.hpp"
#include <cassert>
#include <iostream>
using namespace reamier;
int main() {
    using namespace appearance;
    static_assert(read_percent("1:75")==75 && read_percent("1:200")==200);
    static_assert(read_percent("1:125")==125 && read_percent("1:0125")==100);
    static_assert(read_percent("1:125%")==100 && read_percent("2:150")==100);
    static_assert(!parse_percent("201") && !parse_percent("74") && !parse_percent("-90"));
    static_assert(!parse_percent("90.5") && !parse_percent("") && !parse_percent("9999999999"));
    ruler::State bar;
    int first=0,second=0;
    ruler::View v{&first,2,1.,5.,100,400,60,4};
    assert(!*bar.known(v));
    ruler::Ranges ranges;
    ranges.gpu={{0,40},{320,400}};
    ranges.ram={{10,20},{80,81}};
    assert(bar.update(v,"12:0:5",ranges));
    assert(std::string(bar.known(v))=="12:0:5");
    assert(!bar.update(v,"same",{}));
    int hits=0;
    bar.paint([&](bool ram,int x,int y,int right,int bottom){
        assert(x>=100 && right<=500 && x<right && y>=56 && bottom<=60 && y<bottom);
        if(ram && x==180)assert(right==181 && bottom==60);
        ++hits;
    });
    assert(hits==4);
    for(int i=0;i<7;++i) {
        auto changed=v;
        switch(i){
            case 0:changed.project=&second;break;
            case 1:++changed.revision;break;
            case 2:changed.left=.5;break;
            case 3:changed.right=6;break;
            case 4:changed.width=600;break;
            case 5:changed.offset=99;break;
            case 6:changed.thickness=8;break;
        }
        assert(!*bar.known(changed));
        assert(bar.update(changed,"same",{}) && bar.empty());
        assert(bar.update(v,"12:0:5",ranges));
    }
    for(auto stale:{"waiting","locked","off","closed","unavailable"}) {
        assert(bar.update(v,stale,{}) && bar.empty() && !*bar.known(v));
        assert(bar.update(v,"12:0:5",ranges));
    }
    assert(bar.update(v,"12:0:6",{}) && bar.empty());
    v.width=16384;
    assert(v.columns()==8192);
    assert(bar.update(v,"13:1",{{},{{8191,8192}}}));
    bar.paint([&](bool ram,int x,int,int end,int){
        assert(ram && x==16482 && end==16484);++hits;
    });
    assert(hits==5);
    std::cout<<"Ruler coverage: sparse pixels, viewport, revisions, invalidation and scale passed\n";
}
