// SPDX-License-Identifier: GPL-3.0-or-later
#include "preview_coverage.hpp"
#include <cassert>
#include <iostream>
#include <limits>
#include <string>
using namespace reamier::host;

int main() {
    using coverage::frame_pixels;
    assert(!frame_pixels(0,1,1,2,100));
    assert(!frame_pixels(0,1,0,1,0));
    assert(!frame_pixels(0,1,0,std::numeric_limits<double>::infinity(),10));
    assert((frame_pixels(0,1,.5,1.5,100)==std::pair<int,int>{0,50}));
    assert((frame_pixels(1,2,0,2,4)==std::pair<int,int>{2,4}));
    assert((frame_pixels(16,17,0,128,16)==std::pair<int,int>{2,3}));
    assert(coverage::sample_key(1./30+1e-9,30)==1./30);
    assert(coverage::sample_key(1./40,30)==1./40);
    assert(coverage::grid_index(1001./30000*123,30000./1001)==123);
    std::string mode;
    int n=0;
    while(std::cin>>mode) {
        if(mode=="gate") {
            int owner,ready,complete,grid,expected;
            if(!(std::cin>>owner>>ready>>complete>>grid>>expected) ||
               coverage::visible(owner,ready,complete,grid)!=bool(expected)) return 1;
        } else if(mode=="clip") {
            int a,b,w,x,y;
            if(!(std::cin>>a>>b>>w>>x>>y) || coverage::clip_pixels(a,b,w)!=std::pair<int,int>{x,y}) return 1;
        } else return 1;
        ++n;
    }
    if(n!=261) return 1;
    std::cout<<"Preview coverage: "<<n<<" model comparisons\n";
}
