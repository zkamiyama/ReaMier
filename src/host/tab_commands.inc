// SPDX-License-Identifier: GPL-3.0-or-later
// Entered only on the UI timer. All host actions go through the existing
// REAPER command handlers, never through a paint or pointer callback.
namespace native_tabs {
namespace row=rm_workspace::strip;
constexpr int edit_tab=1, pin_tab=2, close_tab=3, settings_tab=4;

bool current(const Choice& target,bool chosen) {
    auto* p=target.project;
    const auto it=workspaces.find(p);
    const bool same=p && p==EnumProjects(-1,nullptr,0);
    const bool valid=it!=workspaces.end() && it->second.epoch==target.epoch &&
                     it->second.pages.count(target.id);
    const bool safe=same && !GetCurrentProjectInLoadSave() && !(GetPlayStateEx(p)&4) &&
        !pending_render && !in_native_render_command && !GetCapture();
    return row::allowed(same,valid,!audio_workspace,safe,chosen);
}

int context_menu(const Choice& target,const row::Event& event) {
    const auto menu=CreatePopupMenu();
    if(!menu)return 0;
    struct Cleanup {HMENU h; ~Cleanup(){DestroyMenu(h);}} cleanup{menu};
    if(!event.id.empty()) {
        const auto& ws=workspaces.at(target.project);
        auto item=[&](int id,const char* label,int flags=0) {
            InsertMenu(menu,GetMenuItemCount(menu),MF_BYPOSITION|MF_STRING|flags,id,label);
        };
        item(settings_tab,target.id.empty()?"Project Settings...":"Composition Settings...");
        item(edit_tab,"Edit this tab",ws.active==target.id?MF_CHECKED:0);
        item(pin_tab,ws.viewer==target.id?"Unpin Viewer":"Pin Viewer to this tab");
        item(close_tab,"Close this tab",target.id.empty()?MF_GRAYED:0);
        InsertMenu(menu,GetMenuItemCount(menu),MF_BYPOSITION|MF_SEPARATOR,0,nullptr);
    }
    // Share the same commands, checked states and grouping as the main
    // ReaMier menu. Never reuse a native menu handle across invocations.
    build_menu(reamier_menu_id,menu,0,true);
    build_menu(reamier_menu_id,menu,1,true);
    return TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
                          event.x,event.y,0,reaper_host->hwnd_main,nullptr);
}

void dispatch() {
    static bool active=false;
    if(active)return;
    auto event=strip.poll();
    if(!event)return;
    const Choice target{static_cast<ReaProject*>(event->project),shown_epoch,
                        event->id=="@root"?"":event->id};
    if(!current(target,true))return;
    struct Guard {bool& flag; ~Guard(){flag=false;}} guard{active};
    active=true;
    if(event->action!=Action::tool && event->action!=Action::menu) {
        perform(target,event->action,event->target);
        return;
    }
    int cmd=0;
    if(event->action==Action::tool) {
        if(event->tool==row::Tool::more)return;
        cmd=action_id(native_toolbar::commands[int(event->tool)]);
    } else {
        const auto before=load_generation;
        cmd=context_menu(target,*event);
        // A menu is modal. Never hold workspace references across it, or
        // execute the choice on another project or a reopened composition.
        // Root-only projects can share the initial epoch and REAPER may
        // reuse the same project pointer on a replacement load.
        if(before!=load_generation || !current(target,cmd>0))return;
        if(cmd==settings_tab && !event->id.empty()) {
            try {settings_ui::composition(target.project,target.id,target.id.empty()?"project":"composition");}
            catch(const std::exception& ex){ShowMessageBox(ex.what(),"ReaMier Settings",0);}
            return;
        }
        if(cmd==edit_tab || cmd==pin_tab || cmd==close_tab) {
            if(!event->id.empty() && (cmd!=close_tab || !target.id.empty()))
                perform(target,cmd==edit_tab?Action::select:cmd==pin_tab?Action::pin:Action::close);
            return;
        }
    }
    if(cmd>0)Main_OnCommandEx(cmd,0,target.project);
}
} // namespace native_tabs
