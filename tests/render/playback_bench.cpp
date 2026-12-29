// SPDX-License-Identifier: GPL-3.0-or-later
// Linux. Measures paced source delivery, excluding compositing, GPU and WSI.
#include "original_playback.hpp"
#include <iostream>
#include <cmath>
using namespace reamier;
using Clock=std::chrono::steady_clock;
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
int main(int argc,char** argv) try {
    if(argc!=4)throw std::runtime_error("usage: playback-bench ABSOLUTE-4K-30.mp4 direct|ahead FRAME_COUNT");
    const std::string mode=argv[2];
    const int frames=std::stoi(argv[3]);
    if((mode!="direct" && mode!="ahead") || frames<2)throw std::runtime_error("Bad playback benchmark arguments");
    const auto start=Clock::now();
    auto a=original::inspect(argv[1]).asset;
    if(a.frame_rate!=30 || a.width!=3840 || a.height!=2160)throw std::runtime_error("Expected UHD 30fps");
    a.id="video";
    Scene scene;scene.width=a.width;scene.height=a.height;scene.frame_rate=30;scene.media={a};
    scene.snapshot=std::make_shared<int>(1);
    scene.playback_clock=std::make_shared<const std::atomic<std::uint64_t>>(1);
    scene.playback_epoch=1;
    Clip clip;clip.kind=LayerKind::media;clip.source_id=a.id;clip.range={0,Time(frames,30)};
    VideoTrack track;track.clips={clip};scene.tracks={track};
    original::Pool pool;
    auto read=[&](const MediaAsset& asset,Time t,original::Cancel stop){return pool.sample(asset,t,stop);};
    original::Playback window(read,nullptr,512ULL<<20);
    std::uint64_t signature=1,peak=0;
    int fallback=0;
    auto serve=[&](int i){
        const Time t(i,30);
        std::shared_ptr<const DecodedFrame> image;
        if(mode=="ahead") {
            window.plan(scene,t);
            image=window.take(scene,a,t);
            if(!image) ++fallback;
        }
        if(!image) image=read(a,t,{});
        if(!image)throw std::runtime_error("Missing source frame");
        // Sparse signature touches every 64th row. Full byte comparisons run separately.
        for(std::size_t j=0;j<image->rgba.size();j+=3840*4*64+37)signature=signature*31+image->rgba[j];
        peak=std::max(peak,window.stats().bytes);
    };
    serve(0);
    auto base=Clock::now();
    const auto due=[&](int i){return base+std::chrono::nanoseconds(1000000000LL*i/30);};
    std::vector<double> cost;
    int late=0,worst=0,streak=0;
    double max_lag=0;
    for(int i=1;i<frames;++i){
        std::this_thread::sleep_until(due(i));
        auto begin=Clock::now();
        serve(i);
        auto end=Clock::now();
        cost.push_back(ms(end-begin));
        if(end>due(i+1)){++late;worst=std::max(worst,++streak);}else streak=0;
        max_lag=std::max(max_lag,ms(end-due(i+1)));
    }
    const auto stats=window.stats();
    std::sort(cost.begin(),cost.end());
    const auto pct=[&](double p){return cost[std::size_t(std::ceil(p*cost.size()))-1];};
    std::cout<<mode<<" first_ms="<<ms(base-start)<<" deadlines="<<frames-1
             <<" late="<<late<<" consecutive="<<worst<<" worst_lag_ms="<<max_lag
             <<" p50_ms="<<pct(.5)<<" p95_ms="<<pct(.95)<<" p99_ms="<<pct(.99)
             <<" peak_bytes="<<peak<<" ready_hits="<<stats.hits<<" joins="<<stats.waits
             <<" fallback="<<fallback<<" sampled_signature="<<signature<<"\n";
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
