// SPDX-License-Identifier: GPL-3.0-or-later
// REAPER calls stay on the UI thread. Neither the canvas nor its Vulkan
// surface is recreated when switching between the docker and a window.
namespace rv {
namespace {
constexpr char panelSection[]="ReaMier.Viewer";
std::string preference(const char* section,const char* key){
    const char* raw=GetExtState(section,key);
    return raw?raw:"";
}
int panelId(const std::string& layout){
    auto saved=preference(panelSection,layout.c_str());
    for(int i=0;i<16;++i) if(saved==std::to_string(i))return i;
    auto timeline=preference("ReaMier.UI","timelineDocker");
    int occupied=timeline.empty()?-1:std::atoi(timeline.c_str());
    int best=10,slot=0;
    for(int i=0;i<16;++i){
        int rank=rm_workspace::dock_rank(DockGetPosition(i),i,occupied);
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
        if(slot>=0 && slot<16) SetExtState(panelSection,layout.c_str(),std::to_string(slot).c_str(),true);
        place(0);
        DockWindowRemove(panel);
    }
    placement=-1;
    checkDockCanvas=false;
}
bool Window::arrange(bool audio,bool enabled,bool flip){
    const auto mode=preference("ReaMier.UI","mode");
    const std::string next=mode=="Compositing"?"ReaMier.Viewer.Comp":"ReaMier.Viewer.Video";
    const auto key=next+".floating";
    bool floating=preference(panelSection,key.c_str())=="1";
    if(layout!=next) failed=false;
    if(flip){
        floating=placement==2;
        SetExtState(panelSection,key.c_str(),floating?"1":"0",true);
        failed=false;
    }
    int want=rm_workspace::panel_mode(audio,enabled,floating,!failed);
    if(placement!=want || layout!=next){
        release();
        layout=next;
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
                Dock_UpdateDockID(layout.c_str(),panelId(layout));
                DockWindowAddEx(panel,"ReaMier Viewer",layout.c_str(),true);
                DockWindowActivate(panel);
                bool detached=false;
                failed=DockIsChildOfDock(panel,&detached)<0;
#ifndef _WIN32
                if(!failed && !bridge){
                    RECT r{};GetClientRect(panel,&r);
                    void* parent=nullptr;
                    bridge=uintptr_t(SWELL_CreateXBridgeWindow(panel,&parent,&r));
                    embed=uintptr_t(parent);
                    if(bridge && embed)ShowWindow(HWND(bridge),SW_SHOW);
                    else failed=true;
                }
#endif
                if(failed)DockWindowRemove(panel);
            }else failed=true;
            if(failed) want=1;
        }
        placement=want;
        checkDockCanvas=want==2;
        place(want);
        dirty=true;
    }
    if(!placement)return false;
    if(placement==2 && checkDockCanvas && IsWindowVisible(HWND(wrapper))){
        RECT r{};GetClientRect(HWND(wrapper),&r);
        // Wait for an actual client rectangle after attachment. A fresh or
        // collapsed docker can open with room for the bars but no image.
        if(r.right>0 && r.bottom>0){
            checkDockCanvas=false;
            if(!dock_canvas_usable(r.right,r.bottom)){
                release(); // Remember the user's docker; don't write "floating".
                failed=true;placement=1;place(1);dirty=true;
                return true;
            }
        }
    }
#ifndef _WIN32
    if(placement==2){
        RECT r{};GetClientRect(HWND(wrapper),&r);
        if(r.right>0 && r.bottom>0 && (r.right!=w || r.bottom!=h+2*viewer_toolbar_height)){
            SetWindowPos(HWND(bridge),nullptr,0,0,r.right,r.bottom,SWP_NOZORDER|SWP_NOACTIVATE);
            w=r.right;h=r.bottom-2*viewer_toolbar_height;place(2);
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
