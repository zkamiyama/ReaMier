// SPDX-License-Identifier: GPL-3.0-or-later
#include "original_ahead_policy.hpp"
#include <cassert>
#include <iostream>

int main() {
    using namespace reamier::original;
    static_assert(!cursor_room(8,0,1,100) && !cursor_room(0,101,1,100));
    static_assert(cursor_room(7,99,1,100) && !cursor_room(7,99,2,100));
    static_assert(!distant_spare(true,1,1.999,true));
    static_assert(distant_spare(true,1,2.,true));
    int n=0,a,b,c,d,e;
    char test;
    while(std::cin>>test>>a>>b>>c>>d>>e) {
        if(test=='r') assert(cursor_room(a,b,c,d)==bool(e));
        else { assert(test=='d'); assert(distant_spare(a,b,c/4.,d)==bool(e)); }
        ++n;
    }
    assert(n==864);
    std::cout<<n<<" Lean/C++ original cursor budget and placement cases\n";
}
