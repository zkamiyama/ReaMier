// SPDX-License-Identifier: GPL-3.0-or-later
// UI-thread only. A row index is never an action target.
namespace native_tabs {
using Action=rm_workspace::strip::Action;
struct Choice { ReaProject* project; std::uint64_t epoch; std::string id; };
std::map<std::string,Choice> popup;
std::uint64_t serial=0,shown_epoch=0;
std::uint64_t load_generation=0;
rm_workspace::TabStrip strip;
void invalidate(ReaProject* p) {
    ++load_generation;
    popup.clear();
    strip.poll();
    workspaces.erase(p);
    observed_changes.erase(p);
    shown_epoch=0;
}
void refresh_names(ReaProject* p,Workspace& ws,bool force) {
    const int revision=GetProjectStateChangeCount(p);
    if(ws.order.size()<2 || (!force && ws.revision==revision))return;
    Catalog catalog;
    catalog.scan(p);
    for(auto& [id,page]:ws.pages) {
        auto it=catalog.definitions.find(id);
        if(it==catalog.definitions.end())continue;
        page.display=it->second.name;
        for(auto& ch:page.display)if(ch=='\t' || ch=='\r' || ch=='\n')ch=' ';
    }
    ws.revision=revision;
}
std::string label(ReaProject* p,const Workspace& ws,const std::string& id) {
    if(id.empty())return "Root";
    std::string alias;
    char raw[4096]{};
    if(GetProjExtState(p,"ReaMier.Project",id.c_str(),raw,sizeof(raw))>0) {
        std::string_view row=raw;
        if(row.substr(0,2)=="C\t") {
            const auto parent=row.find('\t',2);
            const auto color=parent==row.npos ? row.npos : row.find('\t',parent+1);
            if(color!=row.npos) {
                const auto name=row.substr(color+1);
                int n=0;
                const auto res=std::from_chars(raw+parent+1,raw+color,n);
                if(res.ec==std::errc{} && res.ptr==raw+color && n>=0 && n<=16 &&
                   name.size()<=512 && name.find_first_not_of(' ')!=name.npos &&
                   std::none_of(name.begin(),name.end(),[](unsigned char ch){return ch<32 || ch==127;})) alias=name;
            }
        }
    }
    return rm_workspace::tab_name(alias,ws.pages.at(id).display,"Comp "+id.substr(1,6));
}
std::string choices(ReaProject* p,bool names) {
    auto& ws=workspaces[p];
    if(names){popup.clear();refresh_names(p,ws,true);}
    std::string text;
    int n=0;
    for(const auto& id:ws.order) {
        text+=std::to_string(n++)+"\t"+(!audio_workspace && ws.viewer==id?"1":"0")+"\t"+scope_token(id);
        if(names) {
            const auto token=std::to_string(++serial);
            popup.emplace(token,Choice{p,ws.epoch,id});
            text+="\t"+label(p,ws,id)+"\t"+token+"\t"+(id==ws.active?"1":"0");
        }
        text+="\n";
    }
    return text;
}
void perform(const Choice& target,Action action,const std::string& drop={}) {
    auto* p=target.project;
    auto it=workspaces.find(p);
    if(p!=EnumProjects(-1,nullptr,0) || it==workspaces.end() || audio_workspace ||
       it->second.epoch!=target.epoch || !it->second.pages.count(target.id))
        throw std::runtime_error("Tab list changed. Reopen Compositions.");
    auto& ws=it->second;
    check_navigation(p);
    const auto id=target.id;
    if(action==Action::move) {
        if(!ws.pages.count(drop) || !rm_workspace::strip::move_tab(ws.order,id,drop))return;
        ws.epoch=++next_epoch;
    } else if(action==Action::select)activate_scope(p,ws,id);
    else if(action==Action::pin)pin_scope(p,ws,id);
    else if(action==Action::close) {
        if(id.empty())throw std::runtime_error("Root cannot be closed.");
        const auto parent=ws.pages.at(id).parent;
        const auto dest=rm_tabs::after_close(ws.active,id,parent,parent!=id && ws.pages.count(parent));
        activate_scope(p,ws,dest);
        ws.viewer=rm_tabs::after_pin_close(ws.viewer,id);
        ws.pages.erase(id);
        ws.order.erase(std::remove(ws.order.begin(),ws.order.end(),id),ws.order.end());
        ws.epoch=++next_epoch;
        publish_viewer();
    }
    popup.clear();
}
void choose(const char* token,const std::string& op) {
    auto it=popup.find(token);
    if(it==popup.end())throw std::runtime_error("Tab list changed. Reopen Compositions.");
    const auto target=it->second;
    perform(target,op=="pintab"?Action::pin:op=="closetab"?Action::close:Action::select);
}
void dispatch();
void refresh(unsigned checks) {
    using Clock=std::chrono::steady_clock;
    static Clock::time_point next{};
    static ReaProject* last=nullptr;
    static std::vector<rm_workspace::strip::Tab> rows;
    static auto colors=rm_workspace::strip::defaults();
    auto* p=EnumProjects(-1,nullptr,0);
    const char* raw=GetExtState("ReaMier.UI","mode");
    const int mode=rm_workspace::menu_workspace(raw?raw:"");
    auto it=workspaces.find(p);
    if(p && it!=workspaces.end() && !(GetPlayStateEx(p)&4)) {
        auto& state=it->second;
        if(state.restore)restore_pending_scope(p);
        if(state.borrowed && !(GetPlayStateEx(p)&5))state.borrowed=false;
        if(state.suspended!=audio_workspace && !pending_render && !in_native_render_command)
            sync_audio_view(p,state,audio_workspace);
    }
    if(!p || audio_workspace || (mode<2 && (it==workspaces.end() ||
       (it->second.order.size()==1 && !it->second.viewer)))) {
        if(last){last=nullptr;rows.clear();strip.clear();rv::set_tab_label("");}
        return;
    }
    auto& ws=workspaces[p];
    if(p!=last || shown_epoch!=ws.epoch || Clock::now()>=next) {
        next=Clock::now()+std::chrono::milliseconds(250);
        // Read live, adjusted colors on the UI timer, never from WM_PAINT.
        colors=rm_workspace::strip::colors([](const char* key) {
            const int value=GetThemeColor(key,0);
            if(value==-1)return -1;
            int r=0,g=0,b=0;
            ColorFromNative(value,&r,&g,&b);
            return (r<<16)|(g<<8)|b;
        },appearance::parse(appearance_state()));
        if(!(GetPlayStateEx(p)&5))refresh_names(p,ws,false);
        rows.clear();
        for(const auto& id:ws.order)
            rows.push_back({scope_token(id),label(p,ws,id),ws.active==id,ws.viewer==id});
        std::string caption;
        if(ws.viewer)caption="Viewer: "+label(p,ws,*ws.viewer)+" [locked]";
        if(!ws.viewer || *ws.viewer!=ws.active) {
            if(ws.viewer)caption+="   |   ";
            caption+="Edit: "+label(p,ws,ws.active);
        }
        rv::set_tab_label(caption);
        last=p;
        shown_epoch=ws.epoch;
    }
#if defined(__linux__) && defined(_WDL_SWELL_H_) && defined(SWELL_PROVIDED_BY_APP)
    using Tooltip=void(*)(const char*,int,int,bool);
    static const auto tip=reinterpret_cast<Tooltip>(reaper_host->GetFunc("TrackCtl_SetToolTip"));
    strip.set_tooltip(tip);
#endif
    strip.update(reaper_host->hwnd_main,p,rows,colors,checks);
}
} // namespace native_tabs
