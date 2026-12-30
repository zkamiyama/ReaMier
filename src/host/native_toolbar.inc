// SPDX-License-Identifier: GPL-3.0-or-later
// REAPER owns placement and customization. A mode transition is a one-shot
// request, never a timer that reopens a toolbar after a manual close.
namespace native_toolbar {
int pending_mode=0;
void request(int mode) {pending_mode=mode;}
void apply(ReaProject* project,int mode,bool explicitRequest) {
    const auto path=std::filesystem::u8path(GetResourcePath())/"reaper-menu.ini";
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    int slot=0;
    const auto size=file.tellg();
    if(size>0 && size<=16*1024*1024) {
        std::string data(static_cast<std::size_t>(size),'\0');
        file.seekg(0);
        if(file.read(data.data(),size))slot=rm_toolbar::installed_slot(data);
    }
    const int command=rm_workspace::toolbar_command(slot);
    if(command) {
        if(rm_workspace::toggle_toolbar(slot,GetToggleCommandStateEx(0,command),mode,true))
            Main_OnCommandEx(command,0,project);
    } else if(explicitRequest) {
        ShowMessageBox("No ReaMier toolbar was found. Close REAPER and run reamier_toolbar in "
            "UserPlugins/ReaMier, or import toolbar/ReaMier.ReaperMenu into a free toolbar.",
            "ReaMier",0);
    }
}

int state(Command cmd) {
    switch(cmd) {
        case Command::audio:
        case Command::video:
        case Command::compositing: {
            const char* mode=GetExtState("ReaMier.UI","mode");
            return rm_workspace::menu_workspace(mode?mode:"")==
                   (cmd==Command::audio?1:cmd==Command::video?2:3);
        }
        case Command::lock_viewer: {
            auto* root=project_root(EnumProjects(-1,nullptr,0));
            const auto it=workspaces.find(root);
            return root && !audio_workspace && it!=workspaces.end() && it->second.viewer.has_value();
        }
        case Command::viewer:return rv::active() && !audio_workspace;
        case Command::ram_preview:return !rv::ram_preview_status().empty();
        default:return -1;
    }
}
int toggle(int id) {
    for(const auto& a:actions) if(a.numeric==id)return state(a.command);
    return -1;
}
void refresh(bool busy) {
    // Run after the workspace script has restored the user's Window Set.
    // Coalesce changes across all playing, recording and loading projects.
    if(pending_mode && !busy) {
        const int mode=pending_mode;
        pending_mode=0;
        try {
            const char* current=GetExtState("ReaMier.UI","mode");
            if(current && rm_workspace::menu_workspace(current)==mode)
                apply(EnumProjects(-1,nullptr,0),mode,false);
        } catch(const std::exception&) {} // A missing menu must not abort the host timer.
    }
    constexpr Command buttons[]={Command::audio,Command::video,Command::compositing,
        Command::viewer,Command::ram_preview,Command::lock_viewer};
    static int last[]={-1,-1,-1,-1,-1,-1};
    static_assert(std::size(last)==std::size(buttons));
    for(std::size_t i=0;i<std::size(buttons);++i) {
        const int next=state(buttons[i]);
        if(last[i]==next)continue;
        last[i]=next;
        if(const int id=action_id(buttons[i]))RefreshToolbar2(0,id);
    }
}
} // namespace native_toolbar
