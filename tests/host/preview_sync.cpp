// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/preview_sync.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

using namespace reamier::preview_sync;

static void check(bool ok) {
    if(!ok)throw std::runtime_error("Unexpected preview timing or preference");
}
static void expect(double value,double wanted) {
    if(!(std::abs(value-wanted)<1.e-11)){
        std::cerr<<"Expected "<<wanted<<", got "<<value<<"\n";
        check(false);
    }
}

int main() {
    for(int ms=-500;ms<=500;++ms) {
        const auto text=std::string(ms<0?"\t":" +")+std::to_string(ms)+"\n";
        int draft=901;
        check(read_ms(text,draft) && ms==draft && parse_ms(text)==ms);
        expect(position(2,ms,true,false,1.5),2-ms*1.5/1000.);
        check(position(2,ms,false,false,1.5)==2);
        check(position(2,ms,true,true,1.5)==2);
        // Integer milliseconds in a 100 ms loop with a nonzero origin.
        // Including both endpoints of each offset sweep checks roundoff
        // where the wrapped result is exactly the first frame.
        for(int t=0;t<100;++t) {
            const int tick=((t-ms)%100+100)%100;
            const auto actual=position((1000+t)/1000.,ms,true,false,1.,1.,1.1);
            check(actual>=1 && actual<1.1);
            expect(actual,(1000+tick)/1000.);
        }
    }
    int old=47;
    check(read_ms("-000500",old) && old==-500);
    for(auto text:{"","\t\n","+","-","- 5","-501","+501","5000","0123x","1e2","1.0",
                   "--2","0x10","1 0","NaN","inf","9999999999999999999999"}){
        check(!read_ms(text,old) && old==-500 && parse_ms(text)==0);
    }
    check(!read_ms(std::string_view("5\0ms",4),old) && old==-500);
    expect(position(.2,500,true,false,1.),0);
    expect(position(.5,-500,true,false,1.,1.,1.1),1.);
    expect(position(1.1,500,true,false,1.,1.,1.1),.6);
    expect(position(1.,-500,true,false,1.,1.,1.),1.5);
    expect(position(1.,-500,true,false,1.,2.,1.),1.5);
    expect(position(1.,500,true,false,1.,-1.,2.),.5);
    expect(position(-.1,-500,true,false,1.),-.1);
    const auto inf=std::numeric_limits<double>::infinity();
    const auto nan=std::numeric_limits<double>::quiet_NaN();
    for(auto speed:{0.,-1.,inf,nan})check(position(1.,100,true,false,speed)==1.);
    check(std::isnan(position(nan,100,true,false,1.)));
    check(position(inf,100,true,false,1.)==inf);
    for(int ms:{0,501,-501,std::numeric_limits<int>::min(),std::numeric_limits<int>::max()})
        check(position(1.,ms,true,false,1.)==1.);
    std::cout<<"Preview offset: 1,001 settings, 100,100 loop samples, bypass and malformed drafts passed\n";
}
