// SPDX-License-Identifier: GPL-3.0-or-later
// One REAPER project, one native undo stack. Only the view is tab-local.
// Never retain a track/item pointer across an Undo or an RPP replacement.
constexpr const char* scope_key="P_EXT:ReaMier.scope";
struct ScopePage {
    std::string parent,instance,display;
    double cursor=0,left=0,right=0,first=0,last=0;
    bool seen=false;
    std::set<std::string> tracks,items,hidden;
};
struct Workspace {
    std::map<std::string,ScopePage> pages{{"",{}}};
    std::vector<std::string> order{""};
    std::string active,saved;
    std::optional<std::string> viewer;
    std::uint64_t epoch=0;
    int revision=-1;
    bool restore=false,suspended=false,used=false,borrowed=false;
};
std::map<ReaProject*,Workspace> workspaces;
std::uint64_t next_epoch=0;
bool audio_workspace=false;
std::string active_scope(ReaProject* p) {
    auto it=workspaces.find(p);
    return it==workspaces.end() ? std::string{} : it->second.active;
}
std::string scope_token(const std::string& s) {return s.empty()?"@root":s;}
std::string track_scope(MediaTrack* t) {return track_text(t,scope_key);}
void set_scope(MediaTrack* t,const std::string& id) {
    if(!id.empty())set_track_text(t,scope_key,id);
}

// REAPER's bulk unselect action adds an "Unselect all items" history
// entry and can skip hidden tracks. The per-item setter does neither.
void clear_scope_selection(ReaProject* p) {
    for(int i=CountSelectedMediaItems(p)-1;i>=0;--i)
        SetMediaItemSelected(GetSelectedMediaItem(p,i),false);
}

// Precompose and Make Unique create native Video lanes in the same undo
// block as the content. Existing track FX, sends, folder depths, takes and
// item GUIDs on the source are never cloned by tab navigation.
void separate_members(ReaProject* project,const std::vector<MediaItem*>& items) {
    std::map<std::pair<std::string,int>,std::vector<MediaItem*>> lanes;
    for(auto* item:items) {
        const auto id=item_text(item,owner_key);
        auto* src=GetMediaItemTrack(item);
        if(!id.empty() && track_scope(src)!=id)
            lanes[{id,int(GetMediaTrackInfo_Value(src,"IP_TRACKNUMBER"))}].push_back(item);
    }
    std::vector<MediaTrack*> made;
    std::vector<std::pair<MediaItem*,MediaTrack*>> moved;
    try {
        for(auto& [key,group]:lanes) {
            auto* original=GetMediaItemTrack(group.front());
            const int index=CountTracks(project);
            InsertTrackInProject(project,index,0);
            auto* t=GetTrack(project,index);
            if(!t)throw std::runtime_error("Cannot allocate a composition track");
            made.push_back(t);
            set_track_text(t,"P_EXT:ReaMier.kind","video");
            set_scope(t,key.first);
            set_track_text(t,"P_EXT:ReaMier.origin",guid(GetTrackGUID(original)));
            const auto name=track_text(original,"P_NAME");
            set_track_text(t,"P_NAME",name.empty()?"Video":name);
            SetMediaTrackInfo_Value(t,"B_SHOWINTCP",0);
            SetMediaTrackInfo_Value(t,"B_SHOWINMIXER",0);
            SetMediaTrackInfo_Value(t,"B_MAINSEND",0);
            for(auto* member:group) {
                if(!MoveMediaItemToTrack(member,t))throw std::runtime_error("Cannot move composition member");
                moved.emplace_back(member,original);
            }
        }
    } catch(...) {
        for(auto& [m,t]:moved)MoveMediaItemToTrack(m,t);
        for(auto* t:made)if(!CountTrackMediaItems(t))DeleteTrack(t);
        throw;
    }
}
