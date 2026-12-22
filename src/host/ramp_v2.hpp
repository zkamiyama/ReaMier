// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace video::ramp {
constexpr int unit=1000000, min_gap=2, max_points=64, max_keys=64, max_times=256, max_frames=4096;
using RGB=std::array<double,3>;
struct Point {
    std::string id;
    int x=0,basis=0,u=333333,v=666667;
    RGB color{};
    std::map<double,int> positions;
    std::map<double,RGB> colors;
};
struct Data { int mode=-1; std::vector<Point> points; };
inline bool supported(const std::string& plugin) {
    return plugin=="reamier.gradient_ramp" || plugin=="reamier.radial_ramp" || plugin=="reamier.gradient_map";
}
inline bool gap(double left,double right) { return right-left>=min_gap; }
inline bool normalized(double x) { return x>=0 && x<=1; }
inline bool tick(int x) {return x>=0 && x<=unit;}
template<class Map,class T,class Blend>
T sample(const Map& keys,T base,double t,Blend blend) {
    if(keys.empty()) return base;
    auto right=keys.lower_bound(t);
    if(right==keys.end()) return T(keys.rbegin()->second);
    if(right==keys.begin() || right->first==t) return T(right->second);
    auto left=std::prev(right);
    return blend(left->second,right->second,(t-left->first)/(right->first-left->first));
}
inline double position(const Point& point,double time) {
    return sample(point.positions,double(point.x),time,[](double a,double b,double f){return a+(b-a)*f;});
}
inline RGB color(const Point& point,double time) {
    return sample(point.colors,point.color,time,[](const RGB& a,const RGB& b,double f) {
        RGB c{}; for(int n=0;n<3;++n) c[n]=a[n]+(b[n]-a[n])*f; return c;
    });
}
inline std::set<double> times(const Data& data) {
    std::set<double> out;
    for(const auto& k:data.points) {
        for(const auto& pair:k.positions) out.insert(pair.first);
        for(const auto& pair:k.colors) out.insert(pair.first);
    }
    return out;
}
inline bool valid(const Data& data) {
    const auto n=data.points.size();
    if(data.mode<0 || data.mode>1 || n<2 || n>max_points) return false;
    std::set<std::string> ids;
    for(std::size_t i=0;i<n;++i) {
        const auto& k=data.points[i];
        if(k.id.empty() || k.id.size()>80 || k.id.find_first_of("~ \t\r\n")!=std::string::npos ||
           !ids.insert(k.id).second || !tick(k.x) || k.basis<0 || k.basis>2 ||
           !tick(k.u) || !tick(k.v) || k.u>k.v || k.positions.size()>max_keys || k.colors.size()>max_keys) return false;
        if((i==0 || i+1==n) && (k.x!=(i==0?0:unit) || !k.positions.empty())) return false;
        for(double v:k.color) if(!normalized(v)) return false;
        for(const auto& pair:k.positions)
            if(!std::isfinite(pair.first) || std::abs(pair.first)>1e9 || !tick(pair.second)) return false;
        for(const auto& pair:k.colors) {
            if(!std::isfinite(pair.first) || std::abs(pair.first)>1e9) return false;
            for(double v:pair.second) if(!normalized(v)) return false;
        }
        if(i) {
            const auto& p=data.points[i-1];
            auto ok=[&](double t){return gap(position(p,t),position(k,t));};
            if(!gap(p.x,k.x) || !ok(0)) return false;
            for(const auto& pair:p.positions) if(!ok(pair.first)) return false;
            for(const auto& pair:k.positions) if(!ok(pair.first)) return false;
        }
    }
    const auto count=times(data).size();
    return count<=max_times && count*n<=max_frames;
}
}

