// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include <cassert>
#include <iostream>

using rm_workspace::Layout;
static bool same(Layout a,Layout b) {
    return a.project==b.project && a.controls==b.controls && a.viewer==b.viewer &&
        a.timeline==b.timeline && a.log==b.log;
}

int main() {
    // Standard REAPER 7.86 Linux profile: 15 bottom IDs, floating #15.
    const int stock[16]{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4};
    const int studio[16]{0,0,1,2,1,3,4,-1,-1,-1,-1,-1,-1,-1,-1,-1};
    const int compact[16]{1,2,0,4,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
    const int one[16]{-1,-1,2,4,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
    const int none[16]{4,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
    {
        assert(same(rm_workspace::plan(stock),{1,1,0,1,1}));
        assert(same(rm_workspace::plan(studio),{2,4,3,0,0}));
        assert(same(rm_workspace::plan(compact),{0,0,1,2,2}));
        assert(same(rm_workspace::plan(one),{2,2,2,2,-1}));
        assert(same(rm_workspace::plan(none),{-1,-1,-1,-1,-1}));
    }
    int samples=0;
    for(int sides[16];std::cin>>sides[0];) {
        for(int j=1;j<16;++j) assert(bool(std::cin>>sides[j]));
        Layout expected{};
        assert(bool(std::cin>>expected.project>>expected.controls>>expected.viewer>>expected.timeline>>expected.log));
        assert(same(rm_workspace::plan(sides),expected));
        ++samples;
    }
    assert(samples==0 || samples==625); // Standalone smoke or complete formal stream.
    std::cout<<samples<<" Lean to native planner cases; ";
    std::cout<<"Stock bottom layout, top/left layout, shared compact docks and unavailable log isolation passed\n";
}
