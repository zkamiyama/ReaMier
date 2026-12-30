// SPDX-License-Identifier: GPL-3.0-or-later
#include "tab_strip.hpp"
#include <cassert>
#include <climits>
#include <iostream>
#include <vector>

int main() {
    using namespace rm_workspace::strip;
    static_assert(may_label(true,true,true,true));
    static_assert(!may_label(true,true,false,true));
    static_assert(!may_label(true,true,true,false));
    static_assert(!may_label(false,true,true,true));
    static_assert(!may_label(true,false,true,true));

    for(int w : {-1,0,16,280,INT_MAX}) assert(!band(w,16).width());
    for(int h : {-1,0,8,65,900,INT_MAX}) assert(!band(1204,h).width());
    for(int h : {12,16,20,24,32,48,64}) {
        const int width=1204*h/16;
        const auto b=band(width,h);
        assert(b.left>=width*60/100 && b.right<=width*87/100);
        assert(b.width()>=h*8 && b.width()<=512 && width-b.right>=6*h);
        assert(b.top>0 && b.height()>=h*3/4 && b.bottom<h);
    }
    assert(!band(16,1204).width()); // left-hand project tabs
    const auto b=band(1204,16);
    std::vector<std::uint32_t> bg(b.width()*b.height(),0x323436);
    assert(uniform(bg.data(),bg.size()) && !uniform(nullptr,0));
    // A single stroke anywhere, even between likely sample points, blocks ink.
    for(auto index : {std::size_t(0),bg.size()/3,bg.size()-1}) {
        bg[index]^=1;
        assert(!uniform(bg.data(),bg.size()));
        bg[index]^=1;
    }
    bg.back()|=0xff000000u; // GDI reserves the fourth byte.
    assert(uniform(bg.data(),bg.size()));
    assert(contrast(0,0xffffff)>20 && contrast(0x757575,0x767676)<1.1);
    assert(contrast(0x323436,0xffffff)>contrast(0x323436,0));
    assert(contrast(0xe1e2e3,0)>contrast(0xe1e2e3,0xffffff));
    std::cout<<"Native project strip: layout, uniform background and ink contrast passed\n";
}
