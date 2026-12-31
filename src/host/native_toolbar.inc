// SPDX-License-Identifier: GPL-3.0-or-later
// REAPER owns placement, visibility and customization. Only the explicit
// "Show ReaMier toolbar" command reads the preset and opens its native window.
namespace native_toolbar {
void show(ReaProject* project) {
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
        if(rm_workspace::toggle_toolbar(slot,GetToggleCommandStateEx(0,command),rm_workspace::show_toolbar,true))
            Main_OnCommandEx(command,0,project);
    } else {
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
            return rm_workspace::menu_workspace(mode?mode:"")==(cmd==Command::audio?1:2);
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
using Tool=rm_workspace::strip::Tool;
constexpr Command commands[]={Command::audio,Command::video,
    Command::workspace_layout,Command::create_video,Command::viewer,Command::ram_preview,
    Command::dock_viewer,Command::lock_viewer,Command::tabs,Command::apply_composition,
    Command::composition_settings};
static_assert(std::size(commands)==int(Tool::more));

// Read each existing toggle once. The composition row consumes the same
// snapshot as the optional toolbar, without querying REAPER in WM_PAINT.
unsigned refresh() {
    constexpr Tool buttons[]={Tool::audio,Tool::video,Tool::viewer,Tool::ram,Tool::lock};
    static int last[]={-1,-1,-1,-1,-1};
    static_assert(std::size(last)==std::size(buttons));
    unsigned checks=0;
    for(std::size_t i=0;i<std::size(buttons);++i) {
        const auto cmd=commands[int(buttons[i])];
        const int next=state(cmd);
        if(next==1)checks|=rm_workspace::strip::bit(buttons[i]);
        if(last[i]==next)continue;
        last[i]=next;
        if(const int id=action_id(cmd))RefreshToolbar2(0,id);
        // Existing user menus may still contain the former workspace button.
        if(cmd==Command::video) {
            if(const int id=action_id(Command::compositing))RefreshToolbar2(0,id);
        }
    }
    return checks;
}
} // namespace native_toolbar
