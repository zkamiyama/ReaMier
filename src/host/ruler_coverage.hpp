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
struct Ranges { Runs gpu,ram; };
struct State {
    View view;
    std::string token;
    Ranges spans;
    bool empty() const {return spans.gpu.empty() && spans.ram.empty();}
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
        const bool changed=!same || spans.ram!=next.ram || spans.gpu!=next.gpu;
        view=v;token=std::move(status);spans=std::move(next);
        return changed;
    }
    template<class Fill> void paint(Fill fill) const {
        if(empty() || view.thickness<1 || view.columns()<1)return;
        const auto edge=[&](int x){
            return view.offset+int(std::int64_t(x)*view.width/view.columns());
        };
        const int top=view.bottom-view.thickness;
        const int split=top+std::max(1,view.thickness/2);
        for(auto [a,b]:spans.gpu)fill(false,edge(a),top,edge(b),spans.ram.empty()?view.bottom:split);
        const int y=spans.gpu.empty() || view.thickness==1?top:split;
        for(auto [a,b]:spans.ram)fill(true,edge(a),y,edge(b),view.bottom);
    }
};
}
