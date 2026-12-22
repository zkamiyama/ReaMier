// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_ram_policy.hpp"
#include <iostream>
#include <limits>

int main(){
    using namespace reamier::detail::viewer_ram;
    char op;
    std::size_t cases=0;
    while(std::cin>>op){
        if(op=='a'){
            std::uint64_t used,n;
            unsigned slots;
            bool accepted,playing,pending,expected;
            std::cin>>used>>n>>slots>>accepted>>playing>>pending>>expected;
            if(admit(used,n,64,32,slots,8,accepted,playing,pending)!=expected)return 1;
        } else if(op=='p') {
            bool same,signaled,retained,expected;
            std::cin>>same>>signaled>>retained>>expected;
            if(publish(same,signaled,retained)!=expected)return 2;
        } else if(op=='r') {
            bool submitted,same,expected;
            std::cin>>submitted>>same>>expected;
            if(retire_source(submitted,same)!=expected)return 6;
        } else return 3;
        ++cases;
    }
    if(cases!=1212 || pool_limit(512ull<<20)!=(64ull<<20) || pool_limit(128ull<<20)!=(16ull<<20) ||
       pool_limit(0)!=0 || !pool_limit(std::numeric_limits<std::uint64_t>::max()))return 4;
    if(admit(std::numeric_limits<std::uint64_t>::max(),4,64,32,0,8,true,false,false))return 5;
    std::cout<<cases<<" Viewer RAM ownership, capacity, and publication decisions match Lean\n";
}
