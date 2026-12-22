#pragma once
#include <string_view>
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
constexpr int dock_rank(int side,int id,int timeline){
    return id==timeline ? 9 : side==2 ? 0 : side==0 ? 1 : side==3 ? 2 : side==1 ? 3 : 8;
}
constexpr int slot_cost(int wanted,int side,bool used) {
    if(side<0 || side>=4) return 32;
    return (used?8:0)+(wanted==side?0:1+side);
}
constexpr bool keep_layout(bool same_epoch,bool resetting,bool valid) {
    return same_epoch && !resetting && valid;
}
struct Layout { int project,controls,viewer,timeline,log; };
// Do not rearrange the other four panels to make room. Prefer an unused
// bottom docker; if none exists, use a native tab in the timeline's bottom docker.
inline int log_slot(const int (&sides)[16],const bool (&used)[16],int timeline) {
    for(int n=0;n<16;++n) if(!used[n] && sides[n]==2) return n;
    return sides[timeline]==2 ? timeline : -1;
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
    const int project=pick(comp?3:1),controls=pick(comp?1:3),viewer=pick(2),timeline=pick(2);
    return {project,controls,viewer,timeline,log_slot(sides,used,timeline)};
}
}
