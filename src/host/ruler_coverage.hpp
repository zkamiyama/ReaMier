// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace reamier::ruler {
constexpr int height(int client,int percent) {
    return std::min(client/4,(4*percent+50)/100);
}
constexpr int dash_length(int thickness,int remaining) {
    return std::min(remaining,std::max(1,thickness));
}
constexpr bool reusable(bool active,bool same_view,bool same_project,bool same_revision) {
    return active && same_view && same_project && same_revision;
}
constexpr bool recover(bool active,bool acquired,bool same_epoch,bool current) {
    return active && acquired && same_epoch && current;
}
struct View {
    void* project=nullptr;
    int revision=0;
    double left=0,right=0;
    int offset=0,width=0,bottom=0,thickness=0;
    int columns() const { return std::min(8192,width); }
    bool matches(const View& v) const {
        return reusable(project && v.project,
            left==v.left && right==v.right && offset==v.offset && width==v.width &&
            bottom==v.bottom && thickness==v.thickness,project==v.project,revision==v.revision);
    }
};
using Runs=std::vector<std::pair<int,int>>;
enum class Tier { gpu,ram,disk };
struct Ranges { Runs gpu,ram,disk; };
struct State {
    View view;
    std::string token;
    Ranges spans;
    bool empty() const {return spans.gpu.empty() && spans.ram.empty() && spans.disk.empty();}
    const char* known(const View& v) const {return view.matches(v)?token.c_str():"";}
    bool update(const View& v,std::string status,Ranges next) {
        const bool same=view.matches(v);
        if(status=="same" && same && !token.empty())return false;
        // Native tokens begin with a numeric epoch. Any other response
        // withdraws the old pixels, including failures during publication.
        if(status.empty() || status.front()<'0' || status.front()>'9') {
            const bool visible=!empty();
            *this={};
            return visible;
        }
        const bool changed=!same || spans.ram!=next.ram || spans.gpu!=next.gpu || spans.disk!=next.disk;
        view=v;token=std::move(status);spans=std::move(next);
        return changed;
    }
    template<class Fill> void paint(Fill fill) const {
        if(empty() || view.thickness<1 || view.columns()<1)return;
        const auto edge=[&](int x){
            return view.offset+int(std::int64_t(x)*view.width/view.columns());
        };
        const int top=view.bottom-view.thickness;
        const int liveTiers=int(!spans.gpu.empty())+int(!spans.ram.empty());
        const int diskHeight=spans.disk.empty()?0:view.thickness/(1+liveTiers);
        const int liveBottom=view.bottom-diskHeight;
        // On a collapsed ruler, let the immediate tiers overpaint disk at
        // shared pixels. Start each disk run with ink, even a single pixel.
        const int diskTop=std::min(liveBottom,view.bottom-1);
        const int gap=std::max(1,view.thickness/2);
        for(auto [a,b]:spans.disk) {
            const int end=edge(b);
            for(int x=edge(a);x<end;) {
                const int right=x+dash_length(view.thickness,end-x);
                fill(Tier::disk,x,diskTop,right,view.bottom);
                x=right+std::min(gap,end-right);
            }
        }
        const int split=top+std::max(1,(liveBottom-top)/2);
        for(auto [a,b]:spans.gpu)fill(Tier::gpu,edge(a),top,edge(b),spans.ram.empty()?liveBottom:split);
        const int y=spans.gpu.empty() || liveBottom-top==1?top:split;
        for(auto [a,b]:spans.ram)fill(Tier::ram,edge(a),y,edge(b),liveBottom);
    }
};
}
