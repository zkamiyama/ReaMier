// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.hpp"
#include "viewer_display_cache.hpp"
#include <iostream>
#include <limits>
#include <thread>
namespace rv {
using namespace reamier;
namespace {
#include "viewer_transport_clock.inc"
}
}
int main() {
    rv::IdleInput in{};
    in.speed=1;in.liveInput=true;
    using Clock=rv::Transport;
    using Sample=Clock::Sample;
    // Paired wall time and REAPER playback position, in the original order.
    // One repeated block, followed by a 32 ms advance in 77.1483 ms.
    const Sample origin{10'324'232'200,10.237437500,{}};
    const Sample prefix[]={
        {10'356'685'800,10.269437500,{}},
        {10'387'321'900,10.312104167,{}},
        {10'403'993'800,10.344104167,{}},
        {10'434'438'600,10.344104167,{}}
    };
    const Sample late{10'481'142'100,10.376104167,{}};
    const Sample normal{10'512'385'100,10.429437500,{}};
    auto prime=[&](Clock& clock){
        for(auto s:prefix)if(!clock.update(in,s))return false;
        return clock.sample().at==prefix[2].at;
    };
    Clock clock(in,30,origin);
    if(!prime(clock) || !clock.update(in,late) || clock.sample().at!=late.at ||
       clock.sample().position!=late.position || !clock.update(in,normal)){
        std::cerr<<"Dropped an advancing 30 fps clock after a repeated block\n";
        return 1;
    }
    // A repeat does not refresh the deadline or re-arm outlier recovery.
    Clock twice(in,30,origin);
    if(!prime(twice) || !twice.update(in,late) ||
       !twice.update(in,{late.at+5'000'000,late.position,{}}) ||
       twice.update(in,{late.at+15'000'000,late.position+.055,{}}) ||
       twice.sample().at!=late.at)return 2;
    Clock stale(in,30,origin);
    if(!prime(stale) || stale.update(in,{prefix[2].at+Clock::horizon,late.position,{}}))return 3;
    Clock seek(in,30,origin);
    if(!prime(seek) || seek.update(in,{late.at,late.position+.25,{}}) ||
       seek.update(in,{late.at,late.position-.25,{}}))return 4;
    Clock inactive(in,30,origin);
    if(!prime(inactive))return 5;
    in.liveInput=false;
    if(inactive.update(in,late))return 6;
    // Small backwards steps can pass the ordinary tolerance, but cannot
    // establish the forward motion required to allow another recovery.
    in.liveInput=true;
    Clock backward(in,30,origin);
    if(!prime(backward) || !backward.update(in,late) ||
       !backward.update(in,{late.at+2'000'000,late.position-.001,{}}) ||
       backward.update(in,{late.at+17'000'000,late.position+.054,{}}))return 7;
    // The audio observations have no FPS boundary. In particular, compare
    // just above 30 and below 29.97 to the actual NTSC rational rate.
    for(reamier::Time rate:{reamier::Time(24),reamier::Time(25),reamier::Time(29969,1000),
            reamier::Time(30000,1001),reamier::Time(30001,1000),reamier::Time(48),
            reamier::Time(50),reamier::Time(60)}) {
        Clock multi(in,rate,origin);
        if(!prime(multi) || !multi.update(in,late) || !multi.update(in,normal) ||
           multi.sample().revision)return 8;
    }
    const auto sample=[](unsigned t,int p) {return Sample{t*1'000'000ULL,p*.001,{}};};
    const auto burst=[&](Clock& c) {
        return c.update(in,sample(32,32)) && c.update(in,sample(64,48)) &&
               c.update(in,sample(96,120)) && c.sample().revision==0;
    };
    Clock transient(in,30,sample(0,0)),persistent(in,30,sample(0,0));
    if(!burst(transient) || !burst(persistent))return 9;
    for(int t:{128,160,192,224}) {
        if(!transient.update(in,sample(t,t)) || transient.sample().revision ||
           !persistent.update(in,sample(t,t+24)) ||
           persistent.sample().revision!=std::uint64_t(t>=160) ||
           persistent.sample().position!=sample(t,t+24).position)return 10;
    }
    // A repeat cannot confirm a phase shift or extend the deadline.
    Clock stuck(in,30,sample(0,0));
    if(!burst(stuck) || !stuck.update(in,sample(128,152)) ||
       !stuck.update(in,sample(160,152)) || stuck.sample().revision ||
       stuck.sample().at!=128'000'000 || stuck.update(in,sample(213,152)))return 11;
    // Force a failed non-blocking publication at the exact correction.
    // A subsequent observation carries the revision even after settling.
    Clock busy(in,30,sample(0,0));
    if(!burst(busy) || !busy.update(in,sample(128,152)))return 12;
    bool updated=false;
    {
        std::lock_guard<std::mutex> hold(busy.mutex);
        std::thread timer([&]{updated=busy.update(in,sample(160,184));});
        timer.join();
    }
    if(!updated || busy.sample().revision || busy.published.load()!=0 ||
       !busy.update(in,sample(192,216)) || busy.published.load()!=1 ||
       busy.sample().revision!=1 || busy.sample().at!=192'000'000)return 13;
    Clock reverse(in,30,sample(0,100));
    if(!reverse.update(in,sample(32,132)) || !reverse.update(in,sample(64,140)) ||
       !reverse.update(in,sample(96,172)) || reverse.sample().revision ||
       !reverse.update(in,sample(128,204)) || reverse.sample().revision!=1)return 14;
    // Equal time with a changed position, a rewound timer, nonfinite inputs,
    // speed and loop changes never alter the last published audio sample.
    auto changed=in;
    changed.speed=.5;
    if(clock.update(changed,{normal.at+1,.5,{}}))return 15;
    changed=in;changed.loop_end=12;
    if(clock.update(changed,{normal.at+1,normal.position,{}}) ||
       clock.update(in,{normal.at,normal.position+.001,{}}) ||
       clock.update(in,{normal.at-1,normal.position,{}}) ||
       clock.update(in,{normal.at+1,std::numeric_limits<double>::quiet_NaN(),{}}) ||
       clock.sample().at!=normal.at)return 16;
    // Same stable phase error integrated over the same wall time. Changing
    // timer cadence must not change retention by a whole extra filter step.
    Clock fast(in,30,sample(0,0)),slow(in,30,sample(0,0));
    if(!fast.update(in,sample(32,32)) || !slow.update(in,sample(32,32)) ||
       !fast.update(in,sample(48,56)) || !fast.update(in,sample(64,72)) ||
       !slow.update(in,sample(64,72)) || std::abs(fast.phase-slow.phase)>1e-12)return 17;
    // Preserve the established 50–60 fps tolerance for a single advancing
    // outlier (+52 ms adjacent, +32 ms phase). A second outlier (-52 ms)
    // must not consume another exception before a normal advance.
    for(int fps:{50,60}) {
        Clock high(in,fps,sample(0,0));
        if(!high.update(in,sample(32,32)) || !high.update(in,sample(64,44)) ||
           !high.update(in,sample(96,128)) || high.update(in,sample(160,140)) ||
           high.sample().at!=96'000'000) {
            std::cerr<<"Unexpected high-rate recovery at "<<fps<<" fps\n";
            return 18;
        }
    }
    // On a real REAPER timer a short tick may be followed by a long
    // tick. Replay both adjacent observations, including the phase at
    // the start of each excerpt. Neither pair was a seek.
    const auto replayPair=[&](std::uint64_t block,Sample start,double estimate,Sample a,Sample b) {
        auto device=in;
        device.deviceBlockUs=block;
        Clock c(device,60,start);
        c.starting=false;
        c.phase=estimate;
        if(!c.update(device,a) || !c.recovered || !c.update(device,b) ||
           c.sample().at!=b.at || c.sample().revision || !c.recovered)return false;
        // Pair acceptance does not re-arm another outlier, even if
        // there is a repeated position between these observations.
        if(!c.update(device,{b.at+1'000'000,b.position,{}}) ||
           c.update(device,{b.at+15'000'000,b.position+.045,{}}))return false;
        return c.update(device,{b.at+32'000'000,b.position+.032,{}}) && !c.recovered;
    };
    if(!replayPair(10'667,{1'795'448'505'224'100,11.83720833333347,{}},11.852499601099321,
            {1'795'448'520'234'000,11.890541666666806,{}},{1'795'448'566'541'000,11.901208333333473,{}}) ||
       !replayPair(42'667,{1'795'055'880'139'100,9.6086458333333411,{}},9.5973497012537479,
            {1'795'055'957'984'700,9.6513125000000084,{}},{1'795'055'973'442'800,9.6939791666666757,{}})) {
        std::cerr<<"Dropped a compensating advance in a 60 fps device trace\n";
        return 21;
    }
    // Simulate a 48 kHz device reporting the last whole audio block.
    // Compute block boundaries in integers so an exact boundary never
    // falls one block behind due to floating-point rounding.
    unsigned cases=0;
    for(int fps:{24,25,30,48,50,60,120})for(std::uint64_t block:{256,512,1024,2048}) {
        auto device=in;
        device.deviceBlockUs=(block*1'000'000+47'999)/48'000;
        for(std::uint64_t intervalUs:{15'625,31'250,32'000,33'333,34'250,40'000,47'000}) {
            Clock quantized(device,fps,{0,10.,{}});
            for(unsigned i=1;i<=600;++i) {
                const auto us=i*intervalUs;
                const auto blocks=us*48'000/(block*1'000'000);
                const double position=10.+double(blocks*block)/48'000.;
                if(!quantized.update(device,{us*1000,position,{}}) || quantized.sample().revision) {
                    std::cerr<<"Unexpected clock reset or correction at "<<fps<<" fps, "
                             <<block<<" samples, "<<intervalUs<<" us, tick "<<i<<"\n";
                    return 19;
                }
            }
            ++cases;
        }
    }
    if(cases!=196)return 20;
    std::cout<<"Viewer clock replay and "<<cases<<" quantized playback cases passed\n";
}
