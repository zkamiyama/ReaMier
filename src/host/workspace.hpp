#pragma once
#include <string_view>
#include <string>
#include <algorithm>
#include <cmath>
namespace rm_workspace {
struct MainChord {char key;bool shift;};
constexpr MainChord default_chord(bool settings,bool precompose) {
    if(settings==precompose)return {0,false};
    return {precompose?'P':'K',precompose};
}
// Child items keep their native project times. The wrapper alone starts
// local time at zero, preserving existing audio, envelopes and item IDs.
struct PrecompSpan {
    double first=0,last=0;
    bool include(double position,double length) {
        const auto end=position+length;
        if(!std::isfinite(position) || !std::isfinite(end) || !(position<end))return false;
        if(first>=last){first=position;last=end;}
        else {first=std::min(first,position);last=std::max(last,end);}
        return true;
    }
    double entry(double offset)const {
        return offset>=0 && first+offset<last?first+offset:first;
    }
};
struct TrackTint {int color;bool owned;};
constexpr TrackTint video_tint(bool video,bool tagged,int color,int red) {
    if(video && !(color&0x1000000))return {red,true};
    if(tagged && color==red)return {video?red:0,video};
    return {color,false};
}
constexpr bool show_scrub(bool same,bool current,bool moving){ return same && current && moving; }
constexpr int menu_workspace(std::string_view mode){
    return mode=="Audio" ? 1 : (mode=="Video" || mode=="Compositing") ? 2 : 0;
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
constexpr bool video_top(int count,bool saved) {return !saved && count>=3;}
constexpr bool video_log(bool video,bool builtin,bool running,bool optedIn) {
    return video && builtin && !running && optedIn;
}
inline int thumbnail_pixel(double offset,double zoom,int width) {
    return int(std::lround(std::clamp(offset*zoom,0.,double(width))));
}
constexpr double thumbnail_prefix(double previous,double last) {return std::max(previous,last);}
constexpr bool thumbnail_candidate(double left,double prefix) {return left<prefix;}
constexpr bool thumbnail_visible(bool video,int width,int height,int dpi) {
    return video && 100LL*width>=120LL*dpi && 100LL*height>=54LL*dpi;
}
constexpr bool composition_click(bool plain,bool video,bool safe,bool hit,bool scoped,bool fresh) {
    return plain && video && safe && hit && scoped && fresh;
}
constexpr bool thumbnail_start(bool busy,bool editing,bool live) {return !busy && !editing && live;}
constexpr bool thumbnail_reuse(bool busy,bool playback,bool editing,bool live) {
    return busy && playback && !editing && live;
}
struct Layout { int project,controls,viewer,log; };
// Prefer a free bottom docker. If necessary share the Viewer docker.
inline int log_slot(const int (&sides)[16],const bool (&used)[16],int viewer) {
    for(int n=0;n<16;++n) if(!used[n] && sides[n]==0) return n;
    return sides[viewer]==0 ? viewer : -1;
}
inline Layout plan(const int (&sides)[16],bool saved=false) {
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
    // DockGetPosition: 0 bottom, 1 left, 2 top, 3 right. REAPER owns
    // the physical splitters. Prefer the three top windows in native order.
    int project,viewer,controls;
    if(video_top(int(std::count(sides,sides+16,2)),saved)) {
        project=pick(2);
        viewer=pick(2);
        controls=pick(2);
    } else if(std::find(sides,sides+16,2)!=sides+16) {
        viewer=pick(2);
        project=pick(1);
        controls=pick(3);
    } else {
        project=pick(1);
        viewer=pick(0);
        controls=pick(3);
    }
    return {project,controls,viewer,log_slot(sides,used,viewer)};
}
}
