// SPDX-License-Identifier: GPL-3.0-or-later
// REAPER calls stay on the UI thread. Neither the canvas nor its Vulkan
// surface is recreated when switching between the docker and a window.
namespace rv {
namespace {
constexpr char panelSection[]="ReaMier.UI";
// One native Viewer session. The epoch belongs to the attached window,
// including while another workspace is waiting for its first UI tick.
std::string attachedEpoch;
std::string panelPrefix(const std::string& layout){
    return layout=="ReaMier.Viewer.Comp"?"layout2.Compositing.":"layout2.Video.";
}
std::string preference(const char* section,const char* key){
    const char* raw=GetExtState(section,key);
    return raw?raw:"";
}
int panelId(const std::string& layout){
    for(const auto* field:{"viewer","default.viewer"}){
        const auto saved=preference(panelSection,(panelPrefix(layout)+field).c_str());
        for(int i=0;i<16;++i) if(saved==std::to_string(i)){
            const int side=DockGetPosition(i);
            if(side>=0 && side<4) return i;
        }
    }
    auto timeline=preference("ReaMier.UI","timelineDocker");
    int occupied=timeline.empty()?-1:std::atoi(timeline.c_str());
    int best=10,slot=0;
    for(int i=0;i<16;++i){
        const int side=DockGetPosition(i);
        if(side<0 || side>3) continue;
        int rank=rm_workspace::dock_rank(side,i,occupied);
        if(rank<best){slot=i;best=rank;}
    }
    return slot;
}
#ifndef _WIN32
Window* containerOwner=nullptr;
LRESULT containerProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto* w=containerOwner;
    if(w && uintptr_t(h)==w->wrapper){
        if(msg==WM_CLOSE){w->close=true;return 0;}
        if(msg==WM_SIZE && w->bridge){
            RECT r{};GetClientRect(h,&r);
            SetWindowPos(HWND(w->bridge),nullptr,0,0,r.right,r.bottom,SWP_NOZORDER|SWP_NOACTIVATE);
            w->dirty=true;
        }
    }
    return DefWindowProc(h,msg,wp,lp);
}
#endif
}
void Window::release(){
    if(placement==2 && wrapper){
        auto panel=HWND(wrapper);
        bool floating=false;
        int slot=DockIsChildOfDock(panel,&floating);
        const auto base=panelPrefix(layout);
        const auto epoch=preference(panelSection,(base+"epoch").c_str());
        if(rm_workspace::keep_layout(epoch==attachedEpoch,false,slot>=0 && slot<16 && !floating))
            SetExtState(panelSection,(base+"viewer").c_str(),std::to_string(slot).c_str(),true);
        place(0);
        DockWindowRemove(panel);
    }
    placement=-1;
}
bool Window::arrange(bool audio,bool enabled,bool flip){
    const auto mode=preference("ReaMier.UI","mode");
    const std::string next=mode=="Compositing"?"ReaMier.Viewer.Comp":"ReaMier.Viewer.Video";
    const auto base=panelPrefix(next);
    const auto key=base+"floating";
    const auto epoch=preference(panelSection,(base+"epoch").c_str());
    const bool reset=epoch!=attachedEpoch;
    if(reset || layout!=next) failed=false;
    bool floating=preference(panelSection,key.c_str())=="1";
    if(flip){
        floating=placement==2;
        SetExtState(panelSection,key.c_str(),floating?"1":"0",true);
        failed=false;
    }
    int want=rm_workspace::panel_mode(audio,enabled,floating,!failed);
    if(placement!=want || layout!=next || reset){
        release();
        layout=next;
        attachedEpoch=epoch;
        if(want==2){
#ifdef _WIN32
            wrapper=handle;
#else
            if(!wrapper && SWELL_CreateDialog && SWELL_CreateXBridgeWindow){
                containerOwner=this;
                wrapper=uintptr_t(SWELL_CreateDialog(nullptr,nullptr,nullptr,(DLGPROC)containerProc,0));
            }
#endif
            if(wrapper){
                auto panel=HWND(wrapper);
                const int preferred=panelId(layout);
                failed=true;
                for(int offset=0;offset<16;++offset){
                    const int slot=(preferred+offset)%16;
                    const int side=DockGetPosition(slot);
                    if(offset && (side<0 || side>3)) continue;
                    Dock_UpdateDockID(layout.c_str(),slot);
                    DockWindowAddEx(panel,"ReaMier Viewer",layout.c_str(),true);
                    DockWindowActivate(panel);
                    bool detached=false;
                    if(DockIsChildOfDock(panel,&detached)>=0 && !detached){
                        failed=false;
                        break;
                    }
                    DockWindowRemove(panel);
                }
#ifndef _WIN32
                if(!failed && !bridge){
                    RECT r{};GetClientRect(panel,&r);
                    void* parent=nullptr;
                    bridge=uintptr_t(SWELL_CreateXBridgeWindow(panel,&parent,&r));
                    embed=uintptr_t(parent);
                    if(bridge && embed)ShowWindow(HWND(bridge),SW_SHOW);
                    else {failed=true;DockWindowRemove(panel);}
                }
#endif

            }else failed=true;
            if(failed) want=1;
        }
        placement=want;
        place(want);
        dirty=true;
    }
    if(!placement)return false;
#ifndef _WIN32
    if(placement==2){
        RECT r{};GetClientRect(HWND(wrapper),&r);
        if(r.right>0 && r.bottom>0 && (r.right!=w || r.bottom!=h+2*bar())){
            SetWindowPos(HWND(bridge),nullptr,0,0,r.right,r.bottom,SWP_NOZORDER|SWP_NOACTIVATE);
            resize(r.right,r.bottom);place(2);
        }
    }
#endif
    return placement!=2 || IsWindowVisible(HWND(wrapper));
}
void disposePanel(Window& w){
    w.release();
#ifndef _WIN32
    containerOwner=nullptr;
    if(w.wrapper) DestroyWindow(HWND(w.wrapper));
#endif
}
}
