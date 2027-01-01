// SPDX-License-Identifier: GPL-3.0-or-later
// REAPER UI thread. Scope changes never clone or replace native project data.
void remember_view(ReaProject* p,Workspace& ws) {
    auto& page=ws.pages.at(ws.active);
    // During playback the native transport belongs to the outgoing view.
    // A second switch must not copy that cursor and selection into this page.
    if(rm_tabs::remember_transport(ws.borrowed,page.seen || page.last>page.first)) {
        page.cursor=GetCursorPositionEx(p);
        GetSet_LoopTimeRange2(p,false,false,&page.left,&page.right,false);
        if(p==EnumProjects(-1,nullptr,0))GetSet_ArrangeView2(p,false,0,0,&page.first,&page.last);
    }
    page.tracks.clear();
    page.items.clear();
    page.hidden.clear();
    for(int i=0;i<CountTracks(p);++i) {
        auto* t=GetTrack(p,i);
        if(IsTrackSelected(t))page.tracks.insert(guid(GetTrackGUID(t)));
        if(track_scope(t)==ws.active && !GetMediaTrackInfo_Value(t,"B_SHOWINTCP"))
            page.hidden.insert(guid(GetTrackGUID(t)));
    }
    for(int i=0,n=CountSelectedMediaItems(p);i<n;++i)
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
    const bool current=observed!=observed_changes.end() && observed->second.changes==GetProjectStateChangeCount(p);
    bool needsLayout=false;
    {
        ScopePaint guard;
        if(selection)clear_scope_selection(p);
        else {
            // Undo can restore selected native media from a different page.
            for(int i=CountSelectedMediaItems(p)-1;i>=0;--i) {
                auto* item=GetSelectedMediaItem(p,i);
                if(item_text(item,owner_key)!=ws.active)SetMediaItemSelected(item,false);
            }
        }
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
            if(!selection) {
                if(!rm_tabs::keep_selection(same,mixed) && IsTrackSelected(t))SetTrackSelected(t,false);
                continue;
            }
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
        if(selection)ws.borrowed=!rm_tabs::restore_transport(state&1,state&4);
        if(selection && (page.seen || page.last>page.first) && !ws.borrowed) {
            SetEditCurPos2(p,page.cursor,false,false);
            GetSet_LoopTimeRange2(p,true,false,&page.left,&page.right,false);
            if(page.last>page.first)GetSet_ArrangeView2(p,true,0,0,&page.first,&page.last);
        }
    }
    if(needsLayout)TrackList_AdjustWindows(false);
    if(needsLayout || selection)UpdateArrange();
    if(current)observed->second.changes=GetProjectStateChangeCount(p);
    ws.restore=false;
}

struct PreviewRoute {
    void* editor;
    void* viewer;
    double scale,offset;
    bool different;
    std::uint64_t epoch=0,revision=0;
};
std::shared_ptr<const PreviewRoute> preview_route;
PreviewRoute make_route(ReaProject* p,const Workspace& ws,const std::shared_ptr<const PreparedProject>& snapshot) {
    const PreviewRoute identity{p,p,1,0,ws.active!=*ws.viewer,ws.epoch,snapshot?snapshot->revision:0};
    auto result=identity;
    auto id=ws.active;
    if(!identity.different)return identity;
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
    // One scan of the parent chain per edit or navigation, never per playback tick.
    const auto snapshot=worker->snapshot(p);
    if(old && old->editor==p && old->epoch==ws.epoch && old->revision==(snapshot?snapshot->revision:0))
        return;
    std::atomic_store(&preview_route,std::make_shared<const PreviewRoute>(make_route(p,ws,snapshot)));
}
void check_navigation(ReaProject* p,bool valid=true) {
    if(!rm_tabs::allowed(p && p==EnumProjects(-1,nullptr,0),valid,GetCurrentProjectInLoadSave()!=nullptr,
           pending_render.has_value() || in_native_render_command || (p && (GetPlayStateEx(p)&4))))
        throw std::runtime_error("Composition unavailable. Check the current project and transport.");
}
void reconcile_scope(ReaProject* p,Workspace& ws) {
    if(!ws.restore)return;
    if(ws.order.size()>1) {
        Catalog catalog;
        catalog.scan(p);
        for(auto i=ws.order.begin();i!=ws.order.end();) {
            const auto id=*i;
            if(rm_tabs::keep_scope(id.empty(),catalog.definitions.count(id))) {++i;continue;}
            if(ws.active==id){ws.active.clear();ws.borrowed=false;}
            ws.viewer=rm_tabs::after_pin_close(ws.viewer,id);
            ws.pages.erase(id);
            i=ws.order.erase(i);
            ws.epoch=++next_epoch;
        }
    }
    show_scope(p,ws,false);
    publish_viewer();
}
// A deferred ReaScript can invoke another edit immediately after Undo,
// before the UI timer has had a chance to repair the native track view.
void restore_pending_scope(ReaProject* p) {
    const auto it=workspaces.find(p);
    if(it==workspaces.end() || !it->second.restore || GetCurrentProjectInLoadSave() ||
       p!=EnumProjects(-1,nullptr,0) || (GetPlayStateEx(p)&4) || pending_render || in_native_render_command)return;
    reconcile_scope(p,it->second);
}
void activate_scope(ReaProject* p,Workspace& ws,const std::string& dest) {
    check_navigation(p,ws.pages.count(dest)!=0);
    if(ws.active!=dest) {
        cancel_scope_gestures();
        if(ws.restore) {
            reconcile_scope(p,ws);
            if(!ws.pages.count(dest))throw std::runtime_error("Composition no longer exists");
        }
        remember_view(p,ws);
        ws.active=dest;
        show_scope(p,ws,true);
        ws.epoch=++next_epoch;
    }
    publish_viewer();
}
// Resolve a moved or trimmed instance on the shared project clock. The
// source page always displays its own full span, even for a short instance.
double entry_offset(ReaProject* p,const std::string& owner,const std::string& id,const std::string& instance) {
    if(instance.empty())return 0;
    const auto snapshot=worker->snapshot(p);
    if(!snapshot || !snapshot->error.empty())return 0;
    for(const auto& track:snapshot->scene.tracks)for(const auto& c:track.clips) {
        if(c.id!=instance || c.owner!=owner || c.kind!=LayerKind::composition || c.source_id!=id)continue;
        const auto cursor=Time::from_seconds(GetCursorPositionEx(p));
        const auto at=c.range.contains(cursor)?cursor:c.range.start;
        Scene sampling;
        sampling.animation=[&](const auto& fx,const auto& param,Time time)->std::optional<double> {
            for(const auto& curve:snapshot->automation)
                if(curve.effect_id==fx && curve.parameter_id==param)
                    return curve.sample(time.to_double()*snapshot->scene.frame_rate.to_double());
            return {};
        };
        return video_source_time(sampling,c,at).to_double();
    }
    return 0;
}
void open_source(ReaProject* p,const std::string& id,const std::string& instance={}) {
    check_navigation(p,!audio_workspace && !id.empty() && id!="@root");
    Catalog catalog;
    catalog.scan(p);
    if(!catalog.definitions.count(id))throw std::runtime_error("Unknown composition");
    auto& ws=workspaces[p];
    auto [it,fresh]=ws.pages.try_emplace(id);
    const auto& source=catalog.definitions.at(id);
    if(fresh)ws.order.push_back(id);
    ws.used=true;
    auto& page=it->second;
    if(fresh) {
        rm_workspace::PrecompSpan span;
        if(span.include(source.start,source.duration)) {
            page.left=page.first=span.first;
            page.right=page.last=span.last;
            page.cursor=span.entry(entry_offset(p,ws.active,id,instance));
        }
    }
    if(!instance.empty() && ws.active!=id) {
        page.parent=ws.active;
        page.instance=instance;
        ws.epoch=++next_epoch;
    }
    page.display=source.name;
    activate_scope(p,ws,id);
}
void return_to_parent(ReaProject* p) {
    auto& ws=workspaces[p];
    const auto parent=ws.pages.at(ws.active).parent;
    activate_scope(p,ws,ws.pages.count(parent)?parent:"");
}
void sync_audio_view(ReaProject* p,Workspace& ws,bool audio) {
    if(ws.suspended==audio)return;
    if(audio)ws.saved=ws.active;
    activate_scope(p,ws,audio || !ws.pages.count(ws.saved)?"":ws.saved);
    ws.suspended=audio;
    ws.epoch=++next_epoch;
}
void switch_workspace(ReaProject* p,bool audio) {
    check_navigation(p);
    auto& ws=workspaces[p];
    sync_audio_view(p,ws,audio);
    audio_workspace=audio;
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
