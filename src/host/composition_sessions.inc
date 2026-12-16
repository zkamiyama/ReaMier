// SPDX-License-Identifier: Unlicense
Fingerprint fingerprint(const std::vector<MediaItem*>& items) {
    Fingerprint result;
    for (auto* item : items) {
        auto chunk=item_chunk(item);
        // Selection is editor state and must not cause a conflicting content edit.
        auto pos=chunk.find("\nSEL ");
        if (pos!=std::string::npos) chunk.erase(pos,chunk.find('\n',pos+1)-pos);
        result[item_text(item,"GUID")]=guid(GetTrackGUID(GetMediaItemTrack(item)))+chunk;
    }
    return result;
}

void clean_editor(ReaProject* tab,CompositionEdit& edit) {
    GetSetProjectInfo(tab,"DIRTY",0,true);
    edit.observed=GetProjectStateChangeCount(tab);
}

void sync_editor(ReaProject* tab, CompositionEdit& edit) {
    auto* root=edit.root;
    if (!project_open(root)) throw std::runtime_error("Root is closed");
    capture_project(tab);
    const auto preview=worker->snapshot(tab);
    if (!preview || !preview->error.empty() || !preview->export_error.empty())
        throw std::runtime_error("Resolve editor errors before syncing: "+(preview ? (preview->error.empty() ? preview->export_error : preview->error) : "No snapshot"));
    auto items=composition_tree(tab,"");
    std::size_t count=0;
    for (int i=0;i<CountTracks(tab);++i) count+=CountTrackMediaItems(GetTrack(tab,i));
    if (items.size()!=count)
        throw std::runtime_error("Move non-Video or unlinked items out of the composition tab before syncing");
    auto changed=fingerprint(items);
    if (changed==edit.synced) {
        clean_editor(tab,edit);
        return;
    }
    auto originals=members_of(root,edit.source);
    if (fingerprint(originals)!=edit.originals)
        throw std::runtime_error("Root content changed. Edits preserved in the tab. Resolve the conflict before saving.");
    Catalog catalog;
    catalog.scan(root);
    catalog.graph.replace(edit.source,{});
    catalog.scan(tab,edit.source);
    if (!catalog.graph.valid()) throw std::runtime_error("Composition cycle or nesting exceeds 32");
    std::map<std::string,MediaTrack*> destinations;
    for (int i=0;i<CountTracks(root);++i) {
        auto* track=GetTrack(root,i);
        if (video_track(track)) destinations[guid(GetTrackGUID(track))]=track;
    }
    TrackMap tracks;
    std::vector<MediaItem*> promoted;
    std::vector<MediaTrack*> missing;
    for (auto* item : items) {
        auto scope=item_text(item,owner_key);
        if (!scope.empty()) {
            if (!members_of(root,scope).empty())
                throw std::runtime_error("Existing shared definition cannot be overwritten");
            promoted.push_back(item);
        }
        auto* track=GetMediaItemTrack(item);
        if (tracks.count(track)) continue;
        auto origin=track_text(track,"P_EXT:ReaMier.origin");
        if (origin.empty()) missing.push_back(track);
        else if (!destinations.count(origin)) throw std::runtime_error("Original Video track was removed");
        tracks[track]=destinations[origin];
    }
    Undo_BeginBlock2(root);
    bool modified=false;
    try {
        for (auto* track : missing) {
            const int index=CountTracks(root);
            InsertTrackInProject(root,index,0);
            auto* dest=GetTrack(root,index);
            if (!dest) throw std::runtime_error("Cannot create Root track");
            modified=true;
            set_track_text(dest,"P_EXT:ReaMier.kind","video");
            set_track_text(dest,"P_NAME",track_text(track,"P_NAME"));
            tracks[track]=dest;
        }
        Copies copies;
        copies.clone(items,"",edit.source,tracks);
        for (auto* item : originals) {
            if (!DeleteTrackMediaItem(GetMediaItemTrack(item),item))
                throw std::runtime_error("Cannot replace composition member");
            modified=true;
        }
        capture_project(root);
        const auto snapshot=worker->snapshot(root);
        if (!snapshot || !snapshot->error.empty()) throw std::runtime_error("Invalid Root after composition edit");
        auto refreshed=fingerprint(members_of(root,edit.source));
        for (auto* track : missing) set_track_text(track,"P_EXT:ReaMier.origin",guid(GetTrackGUID(tracks.at(track))));
        copies.committed=true;
        edit.originals.swap(refreshed);

        Undo_EndBlock2(root,"Edit ReaMier composition",UNDO_STATE_ALL);
    } catch (...) {
        Undo_EndBlock2(root,"Cancel composition edit",UNDO_STATE_ALL);
        if (modified) Undo_DoUndo2(root);
        capture_project(root);
        throw;
    }
    MarkProjectDirty(root);
    // Newly precomposed layers now belong to the Root. Subsequent previews read
    // those definitions from there, just like an editor opened from disk.
    for (auto* item : promoted) {
        if (!DeleteTrackMediaItem(GetMediaItemTrack(item),item))
            throw std::runtime_error("Definition saved in Root but the editing tab could not be refreshed");
    }
    if (!promoted.empty()) {
        capture_project(tab);
        changed=fingerprint(members_of(tab,""));
    }
    edit.synced.swap(changed);
    clean_editor(tab,edit);
    for (auto& [other,state] : editing)
        if (other!=tab && state.root==root && project_open(other)) observed_changes.erase(other);
}

void flush_editors(ReaProject* root) {
    for (auto& [tab,edit] : editing)
        if (edit.root==root && project_open(tab)) sync_editor(tab,edit);
}

void return_to_parent(ReaProject* tab) {
    auto it=editing.find(tab);
    if (it==editing.end()) throw std::runtime_error("Open a composition first");
    auto& edit=it->second;
    sync_editor(tab,edit);
    SelectProjectInstance(project_open(edit.back) ? edit.back : edit.root);
}

bool save_root() {
    static bool saving=false;
    if (saving) return false;
    auto* tab=EnumProjects(-1,nullptr,0);
    auto* root=project_root(tab);
    if (root==tab && std::none_of(editing.begin(),editing.end(),[&](const auto& e){return e.second.root==root;}))
        return false;
    saving=true;
    try {
        if (!root) throw std::runtime_error("Root is closed. Recover this tab with Save As.");
        flush_editors(root);
        Main_SaveProject(root,false);
    } catch (const std::exception& e) {
        ShowMessageBox(e.what(),"ReaMier: Root save stopped",0);
    }
    if (project_open(tab) && EnumProjects(-1,nullptr,0)!=tab) SelectProjectInstance(tab);
    saving=false;
    return true;
}
