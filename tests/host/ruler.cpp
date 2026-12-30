// SPDX-License-Identifier: GPL-3.0-or-later
#include "ruler_coverage.hpp"
#include "ui_scale.hpp"
#include <cassert>
#include <iostream>
using namespace reamier;
int main() {
    using namespace appearance;
    using ruler::Tier;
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
    bar.paint([&](Tier tier,int x,int y,int right,int bottom){
        assert(x>=100 && right<=500 && x<right && y>=56 && bottom<=60 && y<bottom);
        if(tier==Tier::ram && x==180)assert(right==181 && bottom==60);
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
    assert(bar.update(v,"13:1",{{},{{8191,8192}}, {}}));
    bar.paint([&](Tier tier,int x,int,int end,int){
        assert(tier==Tier::ram && x==16482 && end==16484);++hits;
    });
    assert(hits==5);

    // Dashes are measured in actual screen pixels, including at widths
    // above the projection cap. A one-column run starts with a visible dash.
    ruler::Ranges disk;
    disk.disk={{1,9},{8191,8192}};
    assert(bar.update(v,"14:1",disk) && !bar.empty());
    ruler::Runs painted;
    bar.paint([&](Tier tier,int x,int y,int end,int bottom){
        assert(tier==Tier::disk && y==56 && bottom==60);
        painted.emplace_back(x,end);
    });
    assert((painted==ruler::Runs{{102,106},{108,112},{114,118},{16482,16484}}));
    assert(!bar.update(v,"same",{}));
    disk.disk.pop_back();
    assert(bar.update(v,"14:2",disk)); // disk-only eviction invalidates the strip
    v.thickness=8;
    assert(bar.update(v,"14:2",disk));
    painted.clear();
    bar.paint([&](Tier tier,int x,int y,int end,int bottom){
        assert(tier==Tier::disk && y==52 && bottom==60);
        painted.emplace_back(x,end);
    });
    assert((painted==ruler::Runs{{102,110},{114,118}}));
    assert(bar.update(v,"waiting",{}) && bar.empty());

    // The same frame can be held in all three tiers. Keep each stripe
    // distinct and bounded, even with a nearly collapsed ruler.
    v.width=400;
    for(int h=1;h<=16;++h) {
        v.thickness=h;
        for(unsigned mask=1;mask<8;++mask) {
            ruler::Ranges overlap;
            if(mask&1)overlap.gpu={{0,11}};
            if(mask&2)overlap.ram={{0,11}};
            if(mask&4)overlap.disk={{0,11}};
            assert(bar.update(v,"15:1",overlap));
            int rows[16]={};
            bar.paint([&](Tier tier,int x,int y,int end,int bottom){
                assert(x>=100 && x<end && end<=111 && y>=60-h && y<bottom && bottom<=60);
                if(x==100)for(int row=y;row<bottom;++row)
                    rows[row-(60-h)]=tier==Tier::gpu?1:tier==Tier::ram?2:4;
            });
            unsigned seen=0;
            for(int row=0;row<h;++row) {
                assert(rows[row]>0);
                if(row)assert(rows[row-1]<=rows[row]);
                seen|=rows[row];
            }
            if(h>=3 || (h==2 && mask!=7))assert(seen==mask);
            if(mask&2)assert(seen&2);
        }
    }
    std::cout<<"Ruler coverage: sparse pixels, viewport, invalidation, scaled disk dashes and overlapping tiers passed\n";
}
