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
}
