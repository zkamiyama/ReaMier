// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_resident_policy.hpp"
#include <iostream>
#include <limits>
using namespace reamier::detail::viewer_resident;
int main() {
    char op;
    unsigned room_count=0,hit_count=0;
    while(std::cin>>op){
        unsigned a,b,c,d,e,f,g,expected;
        if(op=='r' && (std::cin>>a>>b>>c>>d>>e>>f>>g>>expected)) {
            if(room(a,b,c,d,e,f,g)!=bool(expected)) return 1;
            ++room_count;
        } else if(op=='h' && (std::cin>>a>>b>>c>>d>>e>>expected)) {
            if(hit(a,b,c,d,e)!=bool(expected)) return 2;
            ++hit_count;
        } else return 3;
    }
    const auto largest=std::numeric_limits<std::uint64_t>::max();
    if(room(largest,1,0,1,largest,0,4) || room(1,largest,0,1,largest,0,4) ||
       room(0,1,largest,1,largest,0,4) || room(1,0,0,largest,largest,0,4) ||
       !room(largest-1,0,0,1,largest,0,4) || room_count!=540 || hit_count!=32) return 4;
    std::cout<<room_count+hit_count<<" Lean/C++ resident admission, aligned budget and stale/pending cases\n";
}
