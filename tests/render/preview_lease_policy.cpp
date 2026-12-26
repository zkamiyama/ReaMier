// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/renderer.hpp"
#include <iostream>
#include <type_traits>
static_assert(!std::is_copy_constructible_v<reamier::CompletedPreview>);
static_assert(std::is_nothrow_move_constructible_v<reamier::CompletedPreview>);
int main(){
    bool held,consumer,render,consume;
    unsigned count=0;
    while(std::cin>>held>>consumer>>render>>consume){
        if(reamier::preview_ownership::reusable(held)!=render ||
           reamier::preview_ownership::consumable(held,consumer)!=consume) return 1;
        ++count;
    }
    if(count!=4) return 2;
    reamier::CompletedPreview empty;
    bool attempted=false;
    if(std::move(empty).consume([&](auto,int,int){attempted=true;return true;}) || attempted) return 3;
    std::cout<<count<<" Preview lease acceptance cases, 0 differences\n";
}
