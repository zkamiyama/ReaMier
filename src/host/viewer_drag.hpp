// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_transform.hpp"
#include "reamier/model.hpp"
#include "reamier/scrub_policy.hpp"
#include <atomic>
#include <cstdint>
#include <locale>
#include <sstream>

// UI creates the mapping at press. Only a packed pointer or wheel value
// changes between host ticks. No pointer message can prolong a preview.
namespace rv::drag {
constexpr bool gizmo_visible(bool automatic,bool playing,bool loop) {
    return !loop && !(automatic && playing);
}
constexpr bool gizmo_press(bool down,bool stable,bool current) {
    return down && stable && current;
}
constexpr bool gizmo_slot(std::size_t slot,bool move,bool size,bool turn) {
    return slot==0?move:slot<5?size:slot==5 && turn;
}
constexpr bool gizmo_apply(bool valid,bool stopped,bool moved,bool released) {
    return valid && stopped && moved && released;
}
inline auto axes(const gizmo::Values& value,std::size_t slot) {
    return slot==0?std::make_pair(value.x,value.y):
        slot<5?std::make_pair(value.sx,value.sy):std::make_pair(value.degrees,0.);
}
enum class Kind { point, pan, zoom, roi };
struct Field {
    std::string key;
    double low=0,high=0,origin=0,scale=1;
    double value(double uv) const {return std::clamp((uv-origin)/scale,low,high);}
};
using Fields=std::array<Field,2>;
inline bool rebase(std::pair<double,double>& uv,const Fields& fields,const std::string& key,double v) {
    for(unsigned i=0;i<2;++i)if(fields[i].key==key) {
        const double next=fields[i].origin+v*fields[i].scale;
        if(!std::isfinite(next))return false;
        (i?uv.second:uv.first)=next;
        return true;
    }
    return false;
}
struct Projection {
    std::string effect;
    bool transform=false;
    std::vector<std::pair<double,double>> coords;
    std::vector<Fields> fields;
};
inline std::vector<Fields> bindings(const std::string& wire,const std::string& token,size_t count) {
    if(!guide_slot(count,0) || wire.size()>32768)return {};
    std::istringstream in(wire);
    in.imbue(std::locale::classic());
    std::string tag;
    if(!(in>>tag) || tag!=token)return {};
    std::vector<Fields> selected;selected.reserve(count);
    for(size_t i=0;i<count;++i) {
        Fields pair;
        for(auto& f:pair)
            if(!(in>>f.key>>f.low>>f.high>>f.origin>>f.scale) || f.key.size()>128 ||
               !std::isfinite(f.low) || !std::isfinite(f.high) || f.low>f.high ||
               !std::isfinite(f.origin) || !std::isfinite(f.scale) || !f.scale)return {};
        if(pair[0].key==pair[1].key)return {};
        selected.push_back(std::move(pair));
    }
    if(!(in>>std::ws).eof())return {};
    return selected;
}
inline std::optional<Fields> binding(const std::string& wire,const std::string& token,
                                     size_t slot,size_t count) {
    auto fields=bindings(wire,token,count);
    if(slot>=fields.size())return {};
    return std::move(fields[slot]);
}
inline double wheel(double zoom,bool up) {
    return up?std::min(64.,zoom*1.25):std::max(.02,zoom/1.25);
}
// Equal input and refresh rates can straddle the sample boundary:
// one poll sees two new positions and another sees none. Shift only
// an empty slot once per burst. Never replay the intermediate value.
struct WheelCadence {
    std::uint64_t seen=0;
    bool coalesced=false,adjusted=false;
    std::uint64_t delay(std::uint64_t messages,bool unchanged,std::uint64_t period) noexcept {
        coalesced=coalesced || messages-seen>1;
        seen=messages;
        const auto slip=reamier::scrub_policy::wheel_delay(adjusted,coalesced,unchanged,period);
        if(slip)adjusted=true;
        return slip;
    }
};
struct Sample {
    View view{};
    int x0=0,y0=0,x1=-1,y1=-1;
    int mx=0,my=0;
    double x=0,y=0;
    bool valid=true;
    template<class Settings> void apply(Settings& s) const {
        s.zoom=view.zoom;s.panX=view.panX;s.panY=view.panY;
        if(x1>=0 && y1>=0){s.x0=x0;s.y0=y0;s.x1=x1;s.y1=y1;}
    }
};
struct Motion {
    Kind kind=Kind::point;
#ifdef _WIN32
    bool captured=false;
    int originX=0,originY=0;
#endif
    View view{};
    std::pair<int,int> start{};
    Fields fields{};
    reamier::Affine local=reamier::identity_affine;
    size_t slot=0;
    std::vector<std::pair<double,double>> handles;
    std::optional<gizmo::Frame> frame;
    void bind_transform(std::size_t index) {
        slot=index;
        if(!slot)fields={Field{"translate_x"},Field{"translate_y"}};
        else if(slot<5)fields={Field{"scale_x"},Field{"scale_y"}};
        else fields={Field{"rotation_degrees"},Field{}};
    }
    std::atomic<std::uint64_t> xy{0};
    std::atomic<double> zoom{1};
    std::atomic<std::uint64_t> wheelMessages{0};
    void move(int x,int y) noexcept {
        xy=(std::uint64_t(std::uint32_t(x))<<32)|std::uint32_t(y);
    }
    Sample read() const noexcept {
        const auto pair=xy.load();
        return at(std::int32_t(pair>>32),std::int32_t(pair));
    }
    Sample at(int x,int y,const reamier::Affine* transform=nullptr) const noexcept {
        Sample out{view};out.mx=x;out.my=y;
        if(kind==Kind::pan) {
            out.view.panX+=double(x)-start.first;
            out.view.panY+=double(y)-start.second;
        } else if(kind==Kind::zoom)out.view.zoom=zoom.load();
        else if(kind==Kind::roi) {
            auto a=view.source(start.first,start.second),b=view.source(x,y);
            out.x0=std::clamp(std::min(a.first,b.first),0,view.iw);
            out.y0=std::clamp(std::min(a.second,b.second),0,view.ih);
            out.x1=std::clamp(std::max(a.first,b.first)+1,0,view.iw);
            out.y1=std::clamp(std::max(a.second,b.second)+1,0,view.ih);
        } else if(frame) {
            const auto changed=frame->edit(view,slot,start,{x,y});
            out.valid=bool(changed);
            if(changed) {
                const auto pair=axes(*changed,slot);
                out.x=pair.first;out.y=pair.second;
            }
        } else {
            out.valid=inside(0,view.w,x) && inside(0,view.h,y);
            auto canvas=view.normalized(x,y);
            auto uv=map_handle(transform?*transform:local,canvas.first,canvas.second,view.iw,view.ih);
            out.x=fields[0].value(uv.first);out.y=fields[1].value(uv.second);
            out.valid=out.valid && std::isfinite(out.x) && std::isfinite(out.y);
        }
        return out;
    }
    void project(const Sample& p,Guide& guide) const {
        if(frame) {
            auto now=*frame;
            if(kind==Kind::point) {
                if(slot==0){now.values.x=p.x;now.values.y=p.y;}
                else if(slot<5){now.values.sx=p.x;now.values.sy=p.y;}
                else now.values.degrees=p.x;
            }
            guide=now.project(p.view);
        } else if(kind==Kind::point) {
            if(slot<guide.points.size())guide.points[slot]={p.mx,p.my};
        } else if(guide.points.size()==handles.size()) {
            for(size_t i=0;i<handles.size();++i)
                guide.points[i]=p.view.screen(handles[i].first,handles[i].second);
        }
    }
};
}
