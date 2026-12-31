#pragma once
#include <string_view>
#include <string>
#include <algorithm>
namespace rm_workspace {
constexpr bool show_scrub(bool same,bool current,bool moving){ return same && current && moving; }
constexpr int menu_workspace(std::string_view mode){
    return mode=="Audio" ? 1 : mode=="Video" ? 2 : mode=="Compositing" ? 3 : 0;
}
constexpr bool pinned(bool offline,bool audio,bool live,bool same_root) {
    return !offline && !audio && live && same_root;
}
template<class T> constexpr T target(bool audio,bool live,T root,T saved) {
    return audio || !live ? root : saved;
}
constexpr double parent_time(double start,double origin,double rate,double at) {
    return start+(at-origin)/rate;
}
constexpr int panel_mode(bool audio,bool enabled,bool floating,bool supported){
    return audio || !enabled ? 0 : floating || !supported ? 1 : 2;
}
inline std::string tab_name(const std::string& alias,const std::string& take,const std::string& fallback) {
    if(!alias.empty())return alias;
    return take.empty() || take=="Composition" ? fallback : take;
}
// A menu item denotes a particular live document, not its tab position.
template<class T> constexpr T destination(T current,T chosen,bool sameDoc,bool sameFamily,bool live,bool synced) {
    return sameDoc && sameFamily && live && synced ? chosen : current;
}
constexpr bool keep_link(bool live,bool sameDoc,bool sameRoot) {
    return live && sameDoc && sameRoot;
}
constexpr bool handoff(bool changed,bool live,bool editors,bool loading) {
    return changed && live && editors && !loading;
}
constexpr bool open_toolbar(int slot,int state,bool owned) {
    return owned && slot>=1 && slot<=32 && state==0;
}
// Values 1..3 are workspace selections, never native toolbar requests.
inline constexpr int show_toolbar=4;
constexpr bool toggle_toolbar(int slot,int state,int request,bool owned) {
    return request==show_toolbar && open_toolbar(slot,state,owned);
}
constexpr int toolbar_command(int n) {
    return n<1 || n>32 ? 0 : n<=8 ? 41679+n-1 : n<=16 ? 41936+n-9 : 42713+n-17;
}
constexpr int dock_rank(int side) {
    return side==2 ? 0 : side==0 ? 1 : side==3 ? 2 : side==1 ? 3 : 8;
}
constexpr int slot_cost(int wanted,int side,bool used) {
    if(side<0 || side>=4) return 32;
    return (used?8:0)+(wanted==side?0:1+side);
}
constexpr bool keep_layout(bool same_epoch,bool resetting,bool valid) {
    return same_epoch && !resetting && valid;
}
struct Layout { int project,controls,viewer,log; };
// Prefer a free bottom docker. If necessary share the Viewer docker.
inline int log_slot(const int (&sides)[16],const bool (&used)[16],int viewer) {
    for(int n=0;n<16;++n) if(!used[n] && sides[n]==2) return n;
    return sides[viewer]==2 ? viewer : -1;
}
inline Layout plan(const int (&sides)[16],bool comp) {
    bool used[16]{};
    auto pick=[&](int wanted) {
        int best=32,slot=0;
        for(int i=0;i<16;++i) {
            const int score=slot_cost(wanted,sides[i],used[i]);
            if(score<best){best=score;slot=i;}
        }
        used[slot]=true;
        return slot;
    };
    const int project=pick(comp?3:1),controls=pick(comp?1:3),viewer=pick(2);
    return {project,controls,viewer,log_slot(sides,used,viewer)};
}
}
