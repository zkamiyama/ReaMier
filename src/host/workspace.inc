// SPDX-License-Identifier: GPL-3.0-or-later
// REAPER UI thread. Scope changes never clone or replace native project data.
void remember_view(ReaProject* p,Workspace& ws) {
    auto& page=ws.pages.at(ws.active);
    page.cursor=GetCursorPositionEx(p);
    GetSet_LoopTimeRange2(p,false,false,&page.left,&page.right,false);
    if(p==EnumProjects(-1,nullptr,0))GetSet_ArrangeView2(p,false,0,0,&page.first,&page.last);
    page.tracks.clear();
    page.items.clear();
    page.hidden.clear();
    for(int i=0;i<CountTracks(p);++i) {
        auto* t=GetTrack(p,i);
        if(IsTrackSelected(t))page.tracks.insert(guid(GetTrackGUID(t)));
        if(track_scope(t)==ws.active && !GetMediaTrackInfo_Value(t,"B_SHOWINTCP"))
            page.hidden.insert(guid(GetTrackGUID(t)));
    }
    for(int i=0;i<CountSelectedMediaItems(p);++i)
        page.items.insert(item_text(GetSelectedMediaItem(p,i),"GUID"));
    page.seen=true;
}

struct ScopePaint {
    ScopePaint(){PreventUIRefresh(1);}
    ~ScopePaint(){PreventUIRefresh(-1);}
};
void show_scope(ReaProject* p,Workspace& ws,bool selection) {
    auto& page=ws.pages.at(ws.active);
    const auto observed=observed_changes.find(p);
    const bool current=observed!=observed_changes.end() && observed->second==GetProjectStateChangeCount(p);
    bool needsLayout=false;
    {
        ScopePaint guard;
        if(selection)SelectAllMediaItems(p,false);
        bool first=true;
        for(int i=0;i<CountTracks(p);++i) {
            auto* t=GetTrack(p,i);
            const auto lane=track_scope(t);
            const auto id=guid(GetTrackGUID(t));
            const bool same=lane==ws.active;
            // Old RPPs may have several scopes on one track. Leave them intact.
            bool mixed=false;
            if(!same && lane.empty() && video_track(t))
                for(int k=0;k<CountTrackMediaItems(t) && !mixed;++k)
                    mixed=item_text(GetTrackMediaItem(t,k),owner_key)==ws.active;
            const bool visible=rm_tabs::visible(ws.active.empty(),same,mixed,!page.hidden.count(id))
                && (!same || !page.hidden.count(id));
            if((GetMediaTrackInfo_Value(t,"B_SHOWINTCP")!=0)!=visible) {
                SetMediaTrackInfo_Value(t,"B_SHOWINTCP",visible?1:0);
                needsLayout=true;
            }
            if(!selection)continue;
            const bool select=page.seen ? page.tracks.count(id)!=0 : visible && first;
            if(IsTrackSelected(t)!=select)SetTrackSelected(t,select);
            if(visible)first=false;
            if((same || mixed) && !page.items.empty())
                for(int k=0;k<CountTrackMediaItems(t);++k) {
                    auto* m=GetTrackMediaItem(t,k);
                    if(page.items.count(item_text(m,"GUID")) && item_text(m,owner_key)==ws.active)
                        SetMediaItemSelected(m,true);
                }
        }
        const int state=GetPlayStateEx(p);
        if(selection && page.seen && rm_tabs::restore_transport(state&1,state&4)) {
            SetEditCurPos2(p,page.cursor,false,false);
            GetSet_LoopTimeRange2(p,true,false,&page.left,&page.right,false);
            if(page.last>page.first)GetSet_ArrangeView2(p,true,0,0,&page.first,&page.last);
        }
    }
    if(needsLayout)TrackList_AdjustWindows(false);
    if(needsLayout || selection)UpdateArrange();
    if(current)observed->second=GetProjectStateChangeCount(p);
    ws.restore=false;
}

struct PreviewRoute {
    void* editor;
    void* viewer;
    double scale,offset;
    bool different;
};
std::shared_ptr<const PreviewRoute> preview_route;
PreviewRoute make_route(ReaProject* p,const Workspace& ws) {
    const PreviewRoute identity{p,p,1,0,ws.active!=*ws.viewer};
    auto result=identity;
    auto id=ws.active;
    if(!identity.different)return identity;
    const auto snapshot=worker->snapshot(p);
    if(!snapshot)return identity;
    for(int depth=0;depth<32 && id!=*ws.viewer;++depth) {
        if(id.empty() || !ws.pages.count(id))return identity;
        const auto& edit=ws.pages.at(id);
        const Clip* selected=nullptr;
        for(const auto& track:snapshot->scene.tracks)for(const auto& c:track.clips) {
            if(c.owner!=edit.parent || c.kind!=LayerKind::composition || c.source_id!=id)continue;
            if(!edit.instance.empty() && c.id!=edit.instance)continue;
            if(selected)return identity;
            selected=&c;
        }
        if(!selected || selected->mapping.loop_range)return identity;
        const auto& c=*selected;
        const double rate=c.mapping.rate.to_double()*(c.reverse_composition?-1:1);
        if(!std::isfinite(rate) || rate==0)return identity;
        const double origin=(c.composition_start+native_video_source_time(c,c.range.start)).to_double();
        result.offset=rm_workspace::parent_time(c.range.start.to_double(),origin,rate,result.offset);
        result.scale/=rate;
        if(!std::isfinite(result.offset) || !std::isfinite(result.scale))return identity;
        id=edit.parent;
    }
    return id==*ws.viewer?result:identity;
}
auto viewer_source(ReaProject* p) {
    const auto it=workspaces.find(p);
    return rv::scoped_view(worker->snapshot(p),audio_workspace || it==workspaces.end() ?
        std::string{} : it->second.viewer.value_or(it->second.active));
}
void publish_viewer() {
    auto* p=EnumProjects(-1,nullptr,0);
    auto it=workspaces.find(p);
    auto old=std::atomic_load(&preview_route);
    if(audio_workspace || it==workspaces.end() || !it->second.viewer) {
        if(old)std::atomic_store(&preview_route,std::shared_ptr<const PreviewRoute>{});
        return;
    }
    auto& ws=it->second;
    const auto route=make_route(p,ws);
    if(!old || old->editor!=p || old->different!=route.different ||
            old->scale!=route.scale || old->offset!=route.offset)
        std::atomic_store(&preview_route,std::make_shared<const PreviewRoute>(route));
}
void check_navigation(ReaProject* p,bool valid=true) {
    if(!rm_tabs::allowed(p && p==EnumProjects(-1,nullptr,0),valid,GetCurrentProjectInLoadSave()!=nullptr,
           pending_render.has_value() || in_native_render_command || (p && (GetPlayStateEx(p)&4))))
        throw std::runtime_error("Composition unavailable. Check the current project and transport.");
}
void activate_scope(ReaProject* p,Workspace& ws,const std::string& dest) {
    check_navigation(p,ws.pages.count(dest)!=0);
    if(ws.active!=dest) {
        cancel_scope_gestures();
        remember_view(p,ws);
        ws.active=dest;
        show_scope(p,ws,true);
        ws.epoch=++next_epoch;
    }
    publish_viewer();
}
void open_source(ReaProject* p,const std::string& id,const std::string& instance={}) {
    check_navigation(p,!audio_workspace && !id.empty() && id!="@root");
    Catalog catalog;
    catalog.scan(p);
    if(!catalog.definitions.count(id))throw std::runtime_error("Unknown composition");
    auto& ws=workspaces[p];
    auto [it,fresh]=ws.pages.try_emplace(id);
    if(fresh)ws.order.push_back(id);
    auto& page=it->second;
    if(!instance.empty() && ws.active!=id) {
        page.parent=ws.active;
        page.instance=instance;
    }
    page.display=catalog.definitions.at(id).name;
    activate_scope(p,ws,id);
}
void return_to_parent(ReaProject* p) {
    auto& ws=workspaces[p];
    const auto parent=ws.pages.at(ws.active).parent;
    activate_scope(p,ws,ws.pages.count(parent)?parent:"");
}
void switch_workspace(ReaProject* p,bool audio) {
    check_navigation(p);
    auto& ws=workspaces[p];
    if(audio!=audio_workspace) {
        if(audio)ws.saved=ws.active;
        activate_scope(p,ws,audio || !ws.pages.count(ws.saved)?"":ws.saved);
        audio_workspace=audio;
        ws.epoch=++next_epoch;
    }
    publish_viewer();
    UpdateArrange();
}
void pin_scope(ReaProject* p,Workspace& ws,const std::string& id) {
    check_navigation(p,!audio_workspace && ws.pages.count(id));
    cancel_scope_gestures();
    if(ws.viewer==id)ws.viewer.reset();
    else ws.viewer=id;
    ws.epoch=++next_epoch;
    publish_viewer();
    UpdateArrange();
}
void toggle_viewer(ReaProject* p) {
    if(!p || audio_workspace)return;
    try {
        auto& ws=workspaces[p];
        pin_scope(p,ws,ws.viewer.value_or(ws.active));
    } catch(const std::exception& error){worker->error(p,error.what());}
}
void clean_workspaces(const std::set<ReaProject*>& live) {
    for(auto i=workspaces.begin();i!=workspaces.end();)
        if(!live.count(i->first))i=workspaces.erase(i);else ++i;
    if(!GetCurrentProjectInLoadSave())publish_viewer();
}
#include "composition_persistence.inc"
