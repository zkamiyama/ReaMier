// SPDX-License-Identifier: GPL-3.0-or-later
// Local reader-only diagnostic. Build/run instructions: docs/original-media.md.
#include "reamier/original_media.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <vector>
using namespace reamier;
using C=std::chrono::steady_clock;
RenderError::RenderError(RenderErrorCode c,std::string e):std::runtime_error(std::move(e)),code_(c){}
double ns(C::time_point t) {return std::chrono::duration<double,std::milli>(C::now()-t).count();}
int main(int argc,char** argv){
  if(argc!=3){std::cerr<<"Usage: original-bench ABSOLUTE-CFR.mp4 sequential|burst|reverse|jog|random|distant\n";return 1;}
  const std::string mode=argv[2];
  if(mode!="sequential" && mode!="burst" && mode!="reverse" && mode!="jog" && mode!="random" && mode!="distant") return 1;
  const auto start=C::now();
  const auto a=original::inspect(argv[1]).asset;
  if(mode=="distant") {
    std::uint64_t reference=0;
    for(int policy:{0,1,2}) {
      original::Pool pool({policy==1,true,policy==2});
      std::vector<double> duration;
      std::uint64_t signature=0xcbf29ce484222325ULL;
      auto sample=[&](int frame) {
        const auto started=C::now();
        const auto f=pool.sample(a,Time(frame,30));
        duration.push_back(ns(started));
        if(!f) throw std::runtime_error("Distant fixture must be at least nine seconds at 30 fps");
        for(auto v:f->rgba) signature=(signature^v)*1099511628211ULL;
      };
      for(int i=0;i<48;++i){sample(20+i);sample(210+i);}
      for(int i=47;i>=0;--i){sample(210+i);sample(20+i);}
      std::sort(duration.begin(),duration.end());
      const auto stats=pool.work();
      std::cout<<(policy==1?"forced":policy==2?"auto":"serial")<<" n="<<duration.size()
               <<" p50_ms="<<duration[duration.size()/2]<<" p95_ms="<<duration[duration.size()*95/100]
               <<" decoded="<<stats.decoded<<" seeks="<<stats.seeks<<" packets="<<stats.demuxed
               <<" demanded_demux_ms="<<double(stats.demux_wall_ns)/1e6
               <<" peak_cursors="<<stats.peak<<" rgba_signature="<<signature<<"\n";
      if(policy && signature!=reference) return 3;
      reference=signature;
    }
    return 0;
  }
  const auto probed=ns(start);
  original::Reader reader(a);
  const auto open=ns(start);
  auto ref=reader.sample(Time(0));
  const auto first=ns(start);
  if(!ref) return 2;
  std::vector<int> frames;
  if(mode=="sequential" || mode=="burst"){
    for(int i=1;i<=240;i++)frames.push_back(i);
  }else if(mode=="reverse"){
    for(int i=1;i<=45;i++)frames.push_back(i);
    for(int i=44;i>=0;i--)frames.push_back(i);
    for(int i=1;i<=61;i++)frames.push_back(i);
    for(int i=60;i>=8;i--)frames.push_back(i);
  }else if(mode=="jog"){
    for(int start=40;start<=480;start+=40)for(int i:{0,1,2,3,2,1,0,1,3,2,0})frames.push_back(start+i);
  }else{
    std::mt19937 gen(0);
    for(int i=0;i<100;i++)frames.push_back(int(gen()%900));
  }
  std::vector<double> elapsed;
  std::uint64_t sig=0xcbf29ce484222325ULL;
  const auto count=reader.decoded();
  for(auto i:frames){
    const auto begin=C::now();
    const auto f=reader.sample(Time(i*1001LL,30000));
    elapsed.push_back(ns(begin));
    if(!f) return 3;
    // Burst minimizes time between requests. Use sequential for byte checks.
    if(mode=="burst") sig=(sig^f->rgba[f->rgba.size()/2])*1099511628211ULL;
    else for(auto v:f->rgba) sig=(sig^v)*1099511628211ULL;
  }
  std::sort(elapsed.begin(),elapsed.end());
  const double total=std::accumulate(elapsed.begin(),elapsed.end(),0.);
  std::cout<<"mode="<<mode<<" probe_ms="<<probed<<" open_ms="<<open<<" first_ms="<<first
           <<" n="<<frames.size()<<" fps="<<frames.size()*1000./total<<" p50_ms="<<elapsed[elapsed.size()/2]
           <<" p95_ms="<<elapsed[std::min(elapsed.size()-1,elapsed.size()*95/100)]<<" p99_ms="<<elapsed[elapsed.size()*99/100]
           <<" decoded="<<reader.decoded()-count<<" reused="<<reader.reused()<<" seeks="<<reader.seeks()
           <<(mode=="burst"?" sample_signature=":" rgba_signature=")<<sig<<"\n";
}
