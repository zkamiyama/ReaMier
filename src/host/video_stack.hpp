// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include "ramp_v2.hpp"
#include <cmath>
#include <iterator>
#include <locale>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace video {
inline std::string split_control(const std::string& original,
                                 const std::map<std::string,std::string>& copies) {
    auto found=copies.find(original);
    return found==copies.end() ? original : found->second;
}
constexpr bool remap_binding(bool take,bool shared,bool matched) {
    return take && shared && matched;
}
inline bool external_stage(const std::string& name) {
    auto pos=name.find('|');
    return name.rfind("@node:",0)==0 && pos!=std::string::npos && pos>6 && pos+1<name.size()
        && name.find('|',pos+1)==std::string::npos;
}
constexpr bool native_curve_binding(bool eligible,bool target,bool linked) {
    return eligible && !target && linked;
}
inline bool vector_binding(bool needs_range,const std::optional<std::pair<double,double>>& range,double low,double high) {
    return !needs_range || (range && range->first==low && range->second==high);
}
constexpr int fixed_vec_route(int arity,int bound,int keyed,bool clock,bool changed,bool safe) {
    if(!safe || arity<2 || arity>4 || bound<0 || bound>arity || keyed<0 || keyed>bound) return 0;
    if(clock) return keyed==arity ? 4 : 3;
    if(!changed) return 1;
    if(bound==0) return 2;
    return bound==arity ? 5 : 0;
}
inline int source(bool bound,bool active,bool keyed) {
    return bound && active ? 2 : keyed ? 1 : 0;
}
inline double local_time(double cursor,double start,double rate) { return (cursor-start)*rate; }
inline int slot(const std::vector<std::string>& tracks,const std::string& id) {
    int index=0;
    for(std::size_t i=0;i<tracks.size();++i) {
        if(tracks[i]!=id) continue;
        if(index || i>=512) return 0;
        index=static_cast<int>(i+1);
    }
    return index;
}
inline bool motion_kind(const std::string& kind) {
    return kind=="text" || kind=="shape";
}
inline bool motion_insert(const std::string& kind,bool current,bool ready,bool recording) {
    return motion_kind(kind) && current && ready && !recording;
}
using Ease=std::array<double,4>;
inline bool can_ease(bool key,bool next,bool bound,const Ease& e) {
    return key && next && !bound &&
        0<=e[0] && e[0]<=1 && 0<=e[2] && e[2]<=1 &&
        -16<=e[1] && e[1]<=16 && -16<=e[3] && e[3]<=16;
}
// Invert the time component before evaluating the value component. Bisection
// stays stable even with vertical tangents. Only sampled on project capture.
inline double ease(const Ease& e,double t) {
    auto cubic=[](double u,double a,double b){
        const auto v=1-u;
        return u*(3*v*(v*a+u*b)+u*u);
    };
    double lo=0,hi=1;
    for(int i=0;i<32;++i) {
        const double u=(hi+lo)*.5, x=cubic(u,e[0],e[2]);
        if(x==t)return cubic(u,e[1],e[3]);
        if(x<t)lo=u;else hi=u;
    }
    return cubic((lo+hi)*.5,e[1],e[3]);
}
struct Curve {
    std::string target;
    double base{};
    std::string bridge;
    std::map<double,double> keys;
    std::optional<std::pair<double,double>> vector_range;
    std::map<double,Ease> easing; // keyed by outgoing local time
    double eval(double t,bool hold=false) const {
        if(keys.empty()) return base;
        auto right=keys.lower_bound(t);
        if(right==keys.end()) return keys.rbegin()->second;
        if(right==keys.begin() || right->first==t) return right->second;
        auto left=std::prev(right);
        if(hold) return left->second;
        double u=(t-left->first)/(right->first-left->first);
        if(!easing.empty()) {
            auto it=easing.find(left->first);
            if(it!=easing.end())u=ease(it->second,u);
        }
        return left->second+(right->second-left->second)*u;
    }
};
inline bool valid_stop(int previous,int x) { return previous<x && x<=1000000; }
inline bool valid_handles(int a,int b) { return 0<=a && a<=b && b<=1000000; }
struct Stop { std::string id; int x; double r,g,b,size=1,opacity=1; bool profile=false; int outgoing=-1,incoming=-1; bool automatic=false; };
inline int grid_words(int w,int h,int c) {
    return w>=2 && w<=64 && h>=2 && h<=64 && (c==2 || c==3) ? w*h*c : 0;
}
constexpr int sample_count(int n) {return n>0 && n<=256 ? n : 0;}
constexpr bool audio_bands(int n) {return n==8 || n==16 || n==32 || n==64 || n==128;}
struct Ghost {std::string id; double axis,radius,gain,r,g,b;};
constexpr int text_mask_size(int w,int h) {return w>=1 && w<=1024 && h>=1 && h<=128?w*h:0;}
inline int nibble(char c) {
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
}
inline bool hex_field(const std::string& data,std::size_t limit) {
    return !data.empty() && data.size()<=limit && data.size()%2==0 &&
        std::all_of(data.begin(),data.end(),[](char c){return nibble(c)>=0;});
}
struct Vertex { std::string id; double components[6]{}; };
struct ToneKnot { std::string id; int x; double y; };
struct Entry {
    int textWidth=0,textHeight=0;
    std::string fontHex,textHex,maskHex;
    std::vector<Vertex> path;
    std::map<double,Entry> frames;
    std::vector<Ghost> ghosts;
    std::string audio;
    int bands=8;
    std::vector<double> weights;
    int columns=0,rows=0,channels=0;
    std::vector<double> grid;
    std::vector<Stop> stops;
    ramp::Data color_ramp;
    std::array<std::vector<ToneKnot>,5> tones;
    bool has_tones() const {
        return std::any_of(tones.begin(),tones.end(),[](const auto& a){return !a.empty();});
    }
    std::string id,plugin,upstream;
    bool enabled{};
    std::map<std::string,Curve> params;
};
// E starts a private effect. P carries numeric keys, R and U select inputs.
// C carries a knot in an RGB master, component, or optional alpha curve.
// K/L carry legacy transfer points; optional J is an Auto Curves segment (Q is manual).
// M carries a mesh, W temporal weights and A audio metadata.
inline std::vector<Entry> parse(const std::string& data,bool nested=false) {
    std::vector<Entry> entries;
    if(data.empty()) return entries;
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    auto require=[](bool ok){if(!ok) throw std::runtime_error("Invalid ReaMier video effect stack");};
    std::string token;
    std::set<std::string> ids,bridges,points;
    require(bool(in>>token) && token=="RM1");
    while(in>>token) {
        if(nested && !entries.empty())
            require(token=="D" || token=="C" || token=="Q" || token=="J" || token=="F" || token=="K" || token=="L" || token=="M" || token=="W");
        if(token=="E") {
            points.clear();
            Entry e;
            require(bool(in>>e.id>>e.plugin>>e.enabled) && ids.insert(e.id).second);
            entries.push_back(std::move(e));
        } else if(token=="H") {
            require(!entries.empty());
            auto& e=entries.back();
            require(e.maskHex.empty() && bool(in>>e.textWidth>>e.textHeight>>e.fontHex>>e.textHex>>e.maskHex));
            require(hex_field(e.fontHex,512) && hex_field(e.textHex,8192) && hex_field(e.maskHex,262144)
                 && e.maskHex.size()==2u*text_mask_size(e.textWidth,e.textHeight));
        } else if(token=="T") {
            double t;
            std::string payload;
            require(!nested && !entries.empty() && bool(in>>t>>payload) && std::isfinite(t));
            auto& frames=entries.back().frames;
            require(frames.empty() || frames.rbegin()->first<t);
            std::replace(payload.begin(),payload.end(),'~',' ');
            auto parsed=parse("RM1 E frame "+entries.back().plugin+" 1 "+payload,true);
            frames.emplace(t,std::move(parsed.front()));
        } else if(token=="D") {
            require(!entries.empty() && entries.back().path.size()<64);
            Vertex v;
            require(bool(in>>v.id) && points.insert(v.id).second);
            for(auto& x:v.components) require(bool(in>>x) && std::abs(x)<=16);
            entries.back().path.push_back(v);
        } else if(token=="F") {
            require(!entries.empty() && entries.back().ghosts.size()<64);
            Ghost g{};
            require(bool(in>>g.id>>g.axis>>g.radius>>g.gain>>g.r>>g.g>>g.b) && points.insert(g.id).second);
            require(g.axis>=-8 && g.axis<=8 && g.radius>=0 && g.radius<=4 && g.gain>=0 && g.gain<=8);
            for(auto v:{g.r,g.g,g.b}) require(v>=0 && v<=1);
            entries.back().ghosts.push_back(g);
        } else if(token=="A") {
            require(!entries.empty());
            auto& e=entries.back();
            require(e.audio.empty() && bool(in>>e.audio>>e.bands) && audio_bands(e.bands));
        } else if(token=="U") {
            require(!entries.empty());
            auto& e=entries.back();
            require(e.upstream.empty() && bool(in>>e.upstream) && e.upstream!=e.id &&
                    (e.upstream=="@input" || external_stage(e.upstream) || ids.count(e.upstream)));
        } else if(token=="W") {
            int count=0;
            require(!entries.empty() && entries.back().weights.empty() && bool(in>>count) && sample_count(count));
            auto& weights=entries.back().weights;
            weights.resize(count);
            for(auto& v:weights) require(bool(in>>v) && v>=0 && v<=1);
        } else if(token=="M") {
            require(!entries.empty());
            auto& e=entries.back();
            require(e.grid.empty() && bool(in>>e.columns>>e.rows>>e.channels));
            int count=grid_words(e.columns,e.rows,e.channels);
            require(count>0);
            e.grid.resize(count);
            for(auto& v:e.grid) require(bool(in>>v) && v>=(e.channels==2?-1:0) && v<=1);
        } else if(token=="I") {
            require(!entries.empty());
            auto& owner=entries.back();
            require(ramp::supported(owner.plugin) && owner.color_ramp.mode==-1);
            require(bool(in>>owner.color_ramp.mode) && owner.color_ramp.mode>=0 && owner.color_ramp.mode<=1);
        } else if(token=="B") {
            require(!entries.empty());
            auto& data=entries.back().color_ramp;
            require(data.mode>=0 && data.points.size()<ramp::max_points);
            ramp::Point point;
            int count=0;
            require(bool(in>>point.id>>point.x>>point.color[0]>>point.color[1]>>point.color[2]>>
                         point.basis>>point.u>>point.v>>count) &&
                    points.insert(point.id).second && count>=0 && count<=ramp::max_keys);
            double last=-1e20;
            for(int k=0;k<count;++k) {
                double t; int x;
                require(bool(in>>t>>x) && std::isfinite(t) && t>last);
                last=t; point.positions.emplace(t,x);
            }
            require(bool(in>>count) && count>=0 && count<=ramp::max_keys);
            last=-1e20;
            for(int k=0;k<count;++k) {
                double t; ramp::RGB c{};
                require(bool(in>>t>>c[0]>>c[1]>>c[2]) && std::isfinite(t) && t>last);
                last=t; point.colors.emplace(t,c);
            }
            data.points.push_back(std::move(point));
        } else if(token=="K" || token=="L") {
            require(!entries.empty());
            auto& stops=entries.back().stops;
            Stop k{};
            require(bool(in>>k.id>>k.x>>k.r>>k.g>>k.b) && points.insert(k.id).second);
            require(stops.empty() ? k.x==0 : valid_stop(stops.back().x,k.x));
            for(auto v:{k.r,k.g,k.b}) require(v>=0 && v<=1);
            k.profile=token=="L";
            if(k.profile) require(bool(in>>k.size>>k.opacity) && k.size>=0 && k.size<=1 && k.opacity>=0 && k.opacity<=1);
            require(stops.empty() || stops.front().profile==k.profile);
            stops.push_back(k);
        } else if(token=="C") {
            require(!entries.empty() && entries.back().plugin=="reamier.curves");
            int c=0;
            ToneKnot k{};
            require(bool(in>>c>>k.id>>k.x>>k.y) && c>=0 && c<5 &&
                    points.insert(k.id).second && k.y>=0 && k.y<=1);
            auto& a=entries.back().tones[c];
            require(a.size()<64 && (a.empty()?k.x==0:valid_stop(a.back().x,k.x)));
            a.push_back(k);
        } else if(token=="J") {
            require(!entries.empty() && entries.back().plugin=="reamier.curves" && !entries.back().stops.empty());
            auto& k=entries.back().stops.back();
            require(!k.profile && k.x<1000000 && !k.automatic && k.outgoing<0);
            k.automatic=true;
        } else if(token=="Q") {
            require(!entries.empty() && !entries.back().stops.empty());
            auto& k=entries.back().stops.back();
            require(!k.automatic && k.outgoing<0 && bool(in>>k.outgoing>>k.incoming) && valid_handles(k.outgoing,k.incoming));
        } else if(token=="Z") {
            std::string name;
            double t;
            Ease e;
            require(!entries.empty() && bool(in>>name>>t>>e[0]>>e[1]>>e[2]>>e[3]) &&
                    std::isfinite(t) && entries.back().params.count(name));
            auto& c=entries.back().params.at(name);
            auto it=c.keys.find(t);
            require(can_ease(it!=c.keys.end(),it!=c.keys.end() && std::next(it)!=c.keys.end(),
                             c.bridge!="-",e) && c.easing.emplace(t,e).second);
        } else if(token=="V") {
            std::string field;
            double low,high;
            require(!entries.empty() && bool(in>>field>>low>>high) && std::isfinite(low) &&
                    std::isfinite(high) && low<high && entries.back().params.count(field));
            auto& c=entries.back().params.at(field);
            require(c.bridge!="-" && c.target.empty() && c.keys.empty() && !c.vector_range);
            c.vector_range=std::make_pair(low,high);
        } else if(token=="R" || token=="G") {
            const auto* field=token=="R"?"map_track":"gradient_track";
            require(!entries.empty() && entries.back().params.count(field));
            auto& c=entries.back().params.at(field);
            require(c.keys.empty() && !c.vector_range && c.bridge=="-" && c.target.empty() && bool(in>>c.target));
        } else {
            std::string name;
            Curve c;
            int count;
            require(token=="P" && !entries.empty() && bool(in>>name>>c.base>>c.bridge>>count)
                && std::isfinite(c.base) && count>=0 && (c.bridge=="-" || bridges.insert(c.bridge).second));
            for(int i=0;i<count;++i) {
                double t,v;
                require(bool(in>>t>>v) && std::isfinite(t) && std::isfinite(v) &&
                        (c.keys.empty() || c.keys.rbegin()->first<t));
                c.keys.emplace_hint(c.keys.end(),t,v);
            }
            require(entries.back().params.emplace(name,std::move(c)).second);
        }
    }
    for(const auto& e:entries) {
        require(e.stops.empty() || e.stops.back().x==1000000);
        require(e.path.empty() || e.path.size()>=3);
        if(e.has_tones()) for(std::size_t channel=0;channel<e.tones.size();++channel) {
            const auto& a=e.tones[channel];
            if(channel==4 && a.empty()) continue; // Older RGB packets imply identity alpha.
            require(a.size()>=2 && a.back().x==1000000);
        }
        if(e.color_ramp.mode>=0) require(ramp::valid(e.color_ramp));
        const int shapes=int(e.color_ramp.mode>=0)+int(e.has_tones())+int(!e.path.empty())+int(!e.stops.empty())+int(!e.ghosts.empty())+int(!e.grid.empty())+int(!e.weights.empty());
        require(nested?shapes==1:shapes+int(!e.frames.empty())<=1);
    }
    for(auto& e:entries) if(e.plugin=="reamier.frame_hold") e.params.erase("step");
    return entries;
}
inline void write_shape(std::ostream& out,const Entry& e) {
    for(const auto& v:e.path) {
        out<<" D "<<v.id;
        for(double x:v.components) out<<" "<<x;
    }
    for(const auto& g:e.ghosts)
        out<<" F "<<g.id<<" "<<g.axis<<" "<<g.radius<<" "<<g.gain<<" "<<g.r<<" "<<g.g<<" "<<g.b;
    if(!e.weights.empty()) {
        out<<" W "<<e.weights.size();
        for(auto v:e.weights) out<<" "<<v;
    }
    if(!e.grid.empty()) {
        out<<" M "<<e.columns<<" "<<e.rows<<" "<<e.channels;
        for(auto v:e.grid) out<<" "<<v;
    }
    for(const auto& k:e.stops) {
        out<<(k.profile?" L ":" K ")<<k.id<<" "<<k.x<<" "<<k.r<<" "<<k.g<<" "<<k.b;
        if(k.profile) out<<" "<<k.size<<" "<<k.opacity;
        if(k.automatic) out<<" J";
        else if(k.outgoing>=0) out<<" Q "<<k.outgoing<<" "<<k.incoming;
    }
    for(std::size_t c=0;c<e.tones.size();++c)
        for(const auto& k:e.tones[c]) out<<" C "<<c<<" "<<k.id<<" "<<k.x<<" "<<k.y;
}
inline std::string shifted(const std::vector<Entry>& entries,double delta) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<std::setprecision(17)<<"RM1";
    for(const auto& e:entries) {
        out<<" E "<<e.id<<" "<<e.plugin<<" "<<e.enabled;
        if(!e.maskHex.empty()) out<<" H "<<e.textWidth<<" "<<e.textHeight<<" "<<e.fontHex<<" "<<e.textHex<<" "<<e.maskHex;
        if(!e.audio.empty()) out<<" A "<<e.audio<<" "<<e.bands;
        if(!e.upstream.empty()) out<<" U "<<e.upstream;
        write_shape(out,e);
        if(e.color_ramp.mode>=0) {
            out<<" I "<<e.color_ramp.mode;
            for(const auto& point:e.color_ramp.points) {
                out<<" B "<<point.id<<" "<<point.x;
                for(double v:point.color) out<<" "<<v;
                out<<" "<<point.basis<<" "<<point.u<<" "<<point.v<<" "<<point.positions.size();
                for(const auto& k:point.positions) out<<" "<<k.first-delta<<" "<<k.second;
                out<<" "<<point.colors.size();
                for(const auto& k:point.colors) {
                    out<<" "<<k.first-delta;
                    for(double v:k.second) out<<" "<<v;
                }
            }
        }
        for(const auto& key:e.frames) {
            std::ostringstream payload;
            payload.imbue(std::locale::classic());
            payload<<std::setprecision(17);
            write_shape(payload,key.second);
            auto raw=payload.str().substr(1);
            std::replace(raw.begin(),raw.end(),' ','~');
            out<<" T "<<key.first-delta<<" "<<raw;
        }
        for(const auto& pair:e.params) {
            const auto& c=pair.second;
            out<<" P "<<pair.first<<" "<<c.base<<" "<<c.bridge<<" "<<c.keys.size();
            if(!c.target.empty()) out<<(pair.first=="map_track"?" R ":" G ")<<c.target;
            for(auto k:c.keys) out<<" "<<k.first-delta<<" "<<k.second;
            for(const auto& [t,ease]:c.easing) {
                out<<" Z "<<pair.first<<" "<<t-delta;
                for(double value:ease)out<<" "<<value;
            }
            if(c.vector_range) out<<" V "<<pair.first<<" "<<c.vector_range->first<<" "<<c.vector_range->second;
        }
    }
    return out.str();
}
}
