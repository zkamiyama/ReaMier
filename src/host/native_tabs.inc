// SPDX-License-Identifier: GPL-3.0-or-later
// All tab and menu state lives on the REAPER UI thread. A menu may stay
// open through a project reload. Its row numbers are never action targets.
namespace native_tabs {
struct Choice {
    ReaProject* from;
    ReaProject* root;
    ReaProject* to;
};
std::map<std::string,Choice> popup;
std::uint64_t serial=0;
ReaProject* previous=nullptr;
rm_workspace::TabStrip strip;

// Match Project's first-reference rule, including inactive takes. A native
// name edit can precede the next timer, so refresh the menu on demand too.
void refresh_names(ReaProject* root,bool force) {
    const auto revision=GetProjectStateChangeCount(root);
    if(std::none_of(editing.begin(),editing.end(),[&](const auto& pair){
        return pair.second.root==root && (force || pair.second.name_revision!=revision);
    }))return;
    Catalog catalog;
    try { catalog.scan(root); }
    catch(const std::exception&) { return; } // Keep the last good names on malformed input.
    for(auto& [tab,edit]:editing) if(edit.root==root) {
        const auto found=catalog.definitions.find(edit.source);
        edit.display=found==catalog.definitions.end() ? "" : found->second.name;
        for(auto& ch:edit.display)if(ch=='\r' || ch=='\n' || ch=='\t')ch=' ';
        edit.name_revision=revision;
    }
}

// Project panel aliases live in Root, separate from take names and file names.
std::string label(ReaProject* p) {
    const auto entry=editing.find(p);
    if(entry==editing.end()) return "Root";
    const auto& edit=entry->second;
    std::string alias;
    char raw[4096]{};
    if(GetProjExtState(edit.root,"ReaMier.Project",edit.source.c_str(),raw,sizeof(raw))>0) {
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
    return rm_workspace::tab_name(alias,edit.display,"Comp "+edit.source.substr(edit.source.empty()?0:1,6));
}

void invalidate(ReaProject* project) {
    popup.clear();
    if(previous==project)previous=nullptr;
    workspaces.erase(project);
    for(auto& [root,ws]:workspaces) {
        if(ws.viewer==project)ws.viewer=nullptr;
        if(ws.saved==project)ws.saved=nullptr;
    }
}

std::string choices(ReaProject* tab,ReaProject* root) {
    popup.clear();
    refresh_names(root,true);
    std::string text;
    const auto state=workspaces.find(root);
    for(int i=0;;++i) {
        auto* p=EnumProjects(i,nullptr,0);
        if(!p)break;
        if(project_root(p)!=root)continue;
        const bool locked=!audio_workspace && state!=workspaces.end() && state->second.viewer==p;
        const auto token=std::to_string(++serial);
        popup.emplace(token,Choice{tab,root,p});
        text+=std::to_string(i)+"\t"+(locked?"1":"0")+"\t"+
              (p==root?"@root":editing.at(p).source)+"\t"+label(p)+"\t"+token+"\n";
    }
    return text;
}

void choose(const char* token) {
    const auto it=popup.find(token);
    if(it==popup.end())throw std::runtime_error("Tab list changed. Reopen Compositions.");
    const auto choice=it->second;
    const auto valid=[&] {
        return popup.count(token) && EnumProjects(-1,nullptr,0)==choice.from &&
               project_open(choice.root) && project_root(choice.from)==choice.root;
    };
    if(!valid() || !in_family(choice.root,choice.to))
        throw std::runtime_error("Project or tab changed. Reopen Compositions.");
    flush_editors(choice.root); // Throws on conflict; never select on failure.
    const bool live=project_open(choice.to);
    auto* dest=rm_workspace::destination(choice.from,choice.to,valid(),
        live && project_root(choice.to)==choice.root,live,true);
    popup.clear();
    if(dest!=choice.to)throw std::runtime_error("Tab closed while syncing edits.");
    if(dest!=choice.from) SelectProjectInstance(dest);
}

// A click on a native project tab is not an action. Observe the switch on
// the host timer. Prioritize the outgoing document before picking a frame.
void sync_changed(ReaProject* priority,bool first) {
    for(auto& [tab,edit]:editing) {
        if((edit.root==priority)!=first)continue;
        if(GetProjectStateChangeCount(tab)==edit.observed && !IsProjectDirty(tab))continue;
        try { sync_editor(tab,edit); }
        catch(const std::exception& error) {
            worker->error(tab,error.what());
            if(first)clog::emit(LogLevel::error,"tabs","sync failed","pending edits retained");
        }
    }
}

ReaProject* handoff(const std::set<ReaProject*>& live) {
    auto* now=EnumProjects(-1,nullptr,0);
    const bool loading=GetCurrentProjectInLoadSave()!=nullptr;
    const bool changed=rm_workspace::handoff(now!=previous,live.count(previous)!=0,!editing.empty(),loading);
    auto* root=changed ? project_root(previous) : nullptr;
    if(!loading)previous=now;
    if(root && live.count(root))sync_changed(root,true);
    return root;
}

void refresh() {
    auto* editor=EnumProjects(-1,nullptr,0);
    auto* root=project_root(editor);
    const auto state=workspaces.find(root);
    auto* pinned=state!=workspaces.end() && !audio_workspace ? state->second.viewer : nullptr;
    // React to navigation and pin changes immediately. Also pick up aliases
    // set without a project revision, without reading metadata on every frame.
    using Clock=std::chrono::steady_clock;
    static Clock::time_point next{};
    static ReaProject *lastEditor=nullptr,*lastPinned=nullptr;
    static std::string caption;
    if(!root || audio_workspace || (!pinned && !editing.count(editor))) {
        caption.clear();
    } else if(caption.empty() || editor!=lastEditor || pinned!=lastPinned || Clock::now()>=next) {
        next=Clock::now()+std::chrono::milliseconds(250);
        refresh_names(root,false);
        lastEditor=editor;
        lastPinned=pinned;
        caption=pinned ? "Viewer: "+label(pinned)+" [locked]" : "";
        if(!pinned || editor!=pinned) {
            if(pinned)caption+="   |   ";
            caption+="Edit: "+label(editor);
        }
    }
    strip.update(reaper_host->hwnd_main,caption);
    rv::set_tab_label(caption);
}
} // namespace native_tabs
