// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer.hpp"
#include <cmath>
#include <locale>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#endif

namespace rv {
struct ScrubRequest {
    int state=0;
    std::string type,id,owner,instance,plugin,key;
    double value=0;
    int x=0;
    double step=0;
    bool playing=false;

    bool same_target(const ScrubRequest& b) const {
        return playing==b.playing && state==b.state && type==b.type && id==b.id && owner==b.owner &&
               instance==b.instance && plugin==b.plugin && key==b.key &&
               (step>0)==(b.step>0);
    }
};
inline std::optional<ScrubRequest> parse_scrub(const char* text,bool direct) {
    if(!text || !*text || std::char_traits<char>::length(text)>4096) return {};
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    ScrubRequest r;
    if(!(in>>r.state>>r.type>>r.id>>r.owner>>r.instance>>r.plugin>>r.key>>r.value) ||
       (r.type!="track" && r.type!="clip") || !std::isfinite(r.value)) return {};
    if(direct && (!(in>>r.x>>r.step) || !std::isfinite(r.step) || r.step<=0 || r.step>32768)) return {};
    if(!(in>>std::ws).eof()) return {};
    return r;
}

// All methods run on the host UI thread. Only the immutable identifiers
// and atomic fields of Scrub cross into the viewer worker.
class ViewerInput {
    using Project=reamier::host::PreparedProject;
    void* editor_=nullptr;
    std::weak_ptr<const Project> source_;
    std::shared_ptr<Scrub> drag_;
    ScrubRequest anchor_;
    double low_=0,high_=0;
#ifdef _WIN32
    HWND window_=nullptr;
    static LRESULT CALLBACK dispatch(HWND window,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
        auto& input=*reinterpret_cast<ViewerInput*>(data);
        if(msg==WM_MOUSEMOVE && (wp&MK_LBUTTON))
            input.move(static_cast<short>(LOWORD(lp)),(wp&MK_CONTROL)!=0,(wp&MK_SHIFT)!=0);
        else if(msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP || msg==WM_CAPTURECHANGED ||
                msg==WM_CANCELMODE || msg==WM_KILLFOCUS || msg==WM_NCDESTROY ||
                (msg==WM_KEYDOWN && wp==VK_ESCAPE))
            input.deactivate();
        return DefSubclassProc(window,msg,wp,lp);
    }
#endif
    void deactivate() noexcept {
        if(drag_) drag_->active=false;
#ifdef _WIN32
        if(window_) RemoveWindowSubclass(window_,dispatch,reinterpret_cast<UINT_PTR>(this));
        window_=nullptr;
#endif
    }
    void sample() noexcept {
        drag_->value=anchor_.value;
        drag_->heartbeat=reamier::perf::ns();
        if(!anchor_.step)return; // Only the panel knows the current ladder rung.
#ifdef _WIN32
        // A missing capture or failed subclass still allows panel-rate updates.
        if(!window_) {
            auto window=GetCapture();
            if(window && SetWindowSubclass(window,dispatch,reinterpret_cast<UINT_PTR>(this),
                                             reinterpret_cast<DWORD_PTR>(this))) window_=window;
        }
        POINT point{anchor_.x,0};
        const bool captured=window_ && window_==GetCapture() && ClientToScreen(window_,&point);
        drag_->modifiers=(GetKeyState(VK_CONTROL)<0?1u:0u)|(GetKeyState(VK_SHIFT)<0?2u:0u);
        drag_->anchor(captured,point.x,anchor_.value,anchor_.step,low_,high_);
#endif
    }
public:
    ViewerInput()=default;
    ~ViewerInput() {clear();}
    ViewerInput(const ViewerInput&)=delete;
    ViewerInput& operator=(const ViewerInput&)=delete;
    void clear() noexcept {
        deactivate();
        drag_.reset();
        source_.reset();
        editor_=nullptr;
    }
    void move(int x,bool ctrl,bool shift) noexcept {
        // No host calls, allocations, scene mutation or lease renewal here.
        if(!drag_ || !drag_->fresh()) {deactivate();return;}
        if(!anchor_.step)return;
        drag_->modifiers=(ctrl?1u:0u)|(shift?2u:0u);
        drag_->value=reamier::scrub_policy::adjust(anchor_.value,anchor_.x,x,anchor_.step,low_,high_,ctrl,shift);
    }
    std::shared_ptr<Scrub> session(void* editor,int state,const std::shared_ptr<const Project>& source,
                                   bool playing=false) {
        if(drag_ && !reamier::scrub_policy::valid_preview(drag_->fresh(),anchor_.playing,playing,
                source && source_.lock()==source && editor==editor_ && state==anchor_.state)) clear();
        return drag_;
    }
    // The timer validates the source snapshot and transport independently.
    // A repeated panel sample needs no scene traversal or renderer lock.
    bool renew(void* editor,const ScrubRequest& next) {
        if(!drag_ || !drag_->fresh() || editor_!=editor || !anchor_.same_target(next) ||
           !(next.value>=low_ && next.value<=high_)) return false;
        anchor_.value=next.value;
        anchor_.x=next.x;
        anchor_.step=next.step;
        sample();
        return true;
    }
    bool update(void* editor,const std::shared_ptr<const Project>& source,ScrubRequest next,
                double low,double high,std::optional<reamier::Effect> insert={}) {
        if(!editor || !source || !(next.value>=low && next.value<=high)) {clear();return false;}
        if(!session(editor,next.state,source,next.playing) || !anchor_.same_target(next)) {
            clear();
            editor_=editor;
            source_=source;
            drag_=std::make_shared<Scrub>();
            drag_->effect=next.owner+"|"+next.instance;
            drag_->key=next.key;
            drag_->id=next.id;
            drag_->type=next.type;
            drag_->insert=std::move(insert);
        }
        anchor_=std::move(next);
        low_=low;
        high_=high;
        sample();
        return true;
    }
};
}
