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
  if(argc!=3){std::cerr<<"Usage: original-bench ABSOLUTE-CFR-720p.mp4 sequential|reverse|jog|random\n";return 1;}
  const std::string mode=argv[2];
  if(mode!="sequential" && mode!="reverse" && mode!="jog" && mode!="random") return 1;
  const auto start=C::now();
  const auto a=original::inspect(argv[1]).asset;
  const auto probed=ns(start);
  original::Reader reader(a);
  const auto open=ns(start);
  auto ref=reader.sample(Time(0));
  const auto first=ns(start);
  if(!ref) return 2;
  std::vector<int> frames;
  if(mode=="sequential"){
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
    for(auto v:f->rgba) sig=(sig^v)*1099511628211ULL;
  }
  std::sort(elapsed.begin(),elapsed.end());
  const double total=std::accumulate(elapsed.begin(),elapsed.end(),0.);
  std::cout<<"mode="<<mode<<" probe_ms="<<probed<<" open_ms="<<open<<" first_ms="<<first
           <<" n="<<frames.size()<<" fps="<<frames.size()*1000./total<<" p50_ms="<<elapsed[elapsed.size()/2]
           <<" p95_ms="<<elapsed[std::min(elapsed.size()-1,elapsed.size()*95/100)]<<" decoded="<<reader.decoded()-count
           <<" rgba_signature="<<sig<<"\n";
}
