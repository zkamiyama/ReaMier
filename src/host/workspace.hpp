#pragma once
#include <initializer_list>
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
// REAPER's public docking API selects an existing edge/slot; it cannot split
// Arrange or create a new edge. Do not compete with Viewer for its docker.
enum DockSide { bottom=0, left=1, top=2, right=3 };
struct Layout { int project,controls,viewer,timeline,log; };
constexpr int first_slot(const int (&sides)[16],int side,int skip=-1,int another=-1) {
    for(int n=0;n<16;++n) if(n!=skip && n!=another && sides[n]==side) return n;
    return -1;
}
inline Layout plan(const int (&sides)[16]) {
    int viewer=-1;
    for(const int side:{top,bottom,right,left}) {
        viewer=first_slot(sides,side);
        if(viewer>=0) break;
    }
    int project=-1;
    for(const int side:{left,right,bottom,top}) {
        project=first_slot(sides,side,viewer);
        if(project>=0) break;
    }
    // With a single attached docker, leave explicit panels reachable as
    // native tabs. Otherwise, a stock all-bottom layout uses just two dockers.
    if(project<0) project=viewer;
    int controls=project;
    if(project>=0 && sides[project]==left) {
        const auto second=first_slot(sides,left,viewer,project);
        if(second>=0) controls=second;
    }
    const auto footer=project>=0 && sides[project]==bottom && project!=viewer
        ? project : first_slot(sides,bottom,viewer);
    return {project,controls,viewer,footer>=0 ? footer : project,footer};
}
}
