// Host objects are resolved exclusively on the UI thread. The bridge only
// compares opaque identities, and never calls the REAPER UI from playback.
struct Workspace {
    ReaProject* saved=nullptr;
    ReaProject* viewer=nullptr;
};
std::map<ReaProject*,Workspace> workspaces;
bool audio_workspace=false;
bool in_family(ReaProject* root,ReaProject* p);
struct PreviewRoute { void* editor; void* viewer; double scale,offset; };
PreviewRoute make_route(ReaProject* editor,ReaProject* viewer) {
    const PreviewRoute identity{editor,viewer,1,0};
    auto result=identity;
    auto* p=editor;
    for(int depth=0;depth<32 && p!=viewer;++depth) {
        auto i=editing.find(p);
        if(i==editing.end() || !in_family(i->second.root,i->second.back)) return identity;
        const auto& edit=i->second;
        p=edit.back;
        const auto snapshot=worker->snapshot(p);
        if(!snapshot) return identity;
        const Clip* selected=nullptr;
        for(const auto& track:snapshot->scene.tracks) for(const auto& c:track.clips) {
            if(!c.owner.empty() || c.kind!=LayerKind::composition || c.source_id!=edit.source) continue;
            if(!edit.instance.empty() && c.id!=edit.instance) continue;
            if(selected) return identity;
            selected=&c;
        }
        if(!selected || selected->mapping.loop_range) return identity;
        const auto& c=*selected;
        const double rate=c.mapping.rate.to_double()*(c.reverse_composition?-1:1);
        if(!std::isfinite(rate) || rate==0) return identity;
        const double origin=(c.composition_start+native_video_source_time(c,c.range.start)).to_double();
        result.offset=rm_workspace::parent_time(c.range.start.to_double(),origin,rate,result.offset);
        result.scale/=rate;
        if(!std::isfinite(result.offset) || !std::isfinite(result.scale)) return identity;
    }
    return p==viewer?result:identity;
}
std::shared_ptr<const PreviewRoute> preview_route;

bool in_family(ReaProject* root,ReaProject* p) {
    if(!root || !p)return false;
    const bool live=project_open(p);
    auto* owner=live ? project_root(p) : nullptr;
    return rm_workspace::keep_link(live,owner!=nullptr,owner==root);
}
void publish_viewer() {
    auto* editor=EnumProjects(-1,nullptr,0);
    auto* root=editor ? project_root(editor) : nullptr;
    auto it=workspaces.find(root);
    auto* viewer=it==workspaces.end()?nullptr:it->second.viewer;
    if(!in_family(root,viewer) || audio_workspace) viewer=nullptr;
    auto old=std::atomic_load(&preview_route);
    PreviewRoute route{};
    try { if(viewer) route=make_route(editor,viewer); }
    catch(const std::exception&) { route={editor,viewer,1,0}; }
    if(viewer && (!old || old->editor!=editor || old->viewer!=viewer ||
                  old->scale!=route.scale || old->offset!=route.offset))
        std::atomic_store(&preview_route,std::make_shared<const PreviewRoute>(route));
    else if(!viewer && old) std::atomic_store(&preview_route,std::shared_ptr<const PreviewRoute>{});
}
void clean_workspaces(const std::set<ReaProject*>& live) {
    for(auto i=workspaces.begin();i!=workspaces.end();) {
        if(!live.count(i->first)) { i=workspaces.erase(i); continue; }
        if(!live.count(i->second.saved) || project_root(i->second.saved)!=i->first) i->second.saved=nullptr;
        if(!live.count(i->second.viewer) || project_root(i->second.viewer)!=i->first) i->second.viewer=nullptr;
        ++i;
    }
    publish_viewer();
}
void switch_workspace(ReaProject* editor,bool audio) {
    auto* root=project_root(editor);
    if(!root) throw std::runtime_error("Root is closed");
    flush_editors(root);
    auto& state=workspaces[root];
    if(!audio_workspace || editor!=root) state.saved=editor;
    auto* dest=rm_workspace::target(audio,in_family(root,state.saved),root,state.saved);
    audio_workspace=audio;
    if(dest!=editor) SelectProjectInstance(dest);
    publish_viewer();
    UpdateArrange();
}
void toggle_viewer(ReaProject* editor) {
    auto* root=project_root(editor);
    if(!root || audio_workspace) return;
    auto& state=workspaces[root];
    state.viewer=in_family(root,state.viewer)?nullptr:editor;
    publish_viewer();
    UpdateArrange();
}
