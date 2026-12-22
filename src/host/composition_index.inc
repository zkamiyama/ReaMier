// Host-side view of legacy and current RPP items. Source IDs are scoped to a Root.
using Fingerprint = std::map<std::string,std::string>;
struct CompositionEdit {
    ReaProject* root;
    ReaProject* back;
    std::string source;
    Fingerprint originals, synced;
    int observed = -1;
    std::string instance{};

};
std::map<ReaProject*,CompositionEdit> editing;
bool project_open(ReaProject* project);
std::string new_id();

ReaProject* project_root(ReaProject* tab) {
    if (!tab) tab=EnumProjects(-1,nullptr,0);
    auto it=editing.find(tab);
    return live_root(tab,it!=editing.end(),it==editing.end() ? nullptr : it->second.root,project_open);
}
struct Definition {
    std::string name;
    double start=0, duration=0;
    int uses=0;
};
struct Catalog {
    CompositionGraph graph;
    std::map<std::string,Definition> definitions;
    std::map<std::string,std::vector<MediaItem*>> members;
    void scan(ReaProject* project, const std::string& scope={}) {
        for (int t=0;t<CountTracks(project);++t) {
            auto* track=GetTrack(project,t);
            if (!video_track(track)) continue;
            for (int i=0;i<CountTrackMediaItems(track);++i) {
                auto* item=GetTrackMediaItem(track,i);
                auto owner=item_text(item,owner_key);
                if (owner.empty()) owner=scope;
                members[owner].push_back(item);
                for (int k=0;k<CountTakes(item);++k) {
                    auto* take=GetTake(item,k);
                    auto raw=take_text(take,layer_key);
                    if (raw.empty()) continue;
                    auto layer=Json::parse(raw,nullptr,false);
                    if (!layer.is_object() || layer.value("kind","")!="composition") continue;
                    auto id=layer.at("source").get<std::string>();
                    graph.link(owner,id);
                    auto& def=definitions[id];
                    if (def.uses++==0) {
                        def.name=take_text(take,"P_NAME");
                        def.start=layer.at("start").get<double>();
                        def.duration=layer.at("duration").get<double>();
                    }
                }
            }
        }
        // Keep definitions discoverable after the last timeline instance is deleted.
        for (const auto& [id,items] : members) if (!id.empty() && !definitions.count(id)) {
            double start=GetMediaItemInfo_Value(items.front(),"D_POSITION"),end=start;
            for (auto* item : items) {
                auto pos=GetMediaItemInfo_Value(item,"D_POSITION");
                start=std::min(start,pos);
                end=std::max(end,pos+GetMediaItemInfo_Value(item,"D_LENGTH"));
            }
            definitions[id]={"Composition",start,end-start,0};
        }
    }
};
std::set<std::string> referenced_scopes(ReaProject* tab, const CompositionEdit& edit) {
    Catalog catalog;
    catalog.scan(edit.root);
    catalog.graph.replace(edit.source,{});
    catalog.scan(tab,edit.source);
    if (!catalog.graph.valid()) throw std::runtime_error("Composition cycle or nesting exceeds 32");
    auto scopes=catalog.graph.descendants(edit.source);

    return scopes;
}

#include "project_folder_undo.inc"

// REAPER can load another RPP into the same ReaProject pointer. Never let an
// editor from the previous document write into the replacement project.
project_config_extension_t document_events{
    [](const char* line,ProjectStateContext* ctx,bool undo,project_config_extension_t*) {
        try { return folder_undo::restore(line,ctx,undo); }
        catch(...) { return false; }
    },
    [](ProjectStateContext* ctx,bool undo,project_config_extension_t*) {
        try { folder_undo::save(ctx,undo); } catch(...) {}
    },
    [](bool undo,project_config_extension_t*) {
        if (undo) return;
        auto* loading=GetCurrentProjectInLoadSave();
        if (!loading) return;
        observed_changes.erase(loading);
        folder_undo::forget(loading);
        for (auto it=editing.begin();it!=editing.end();) {
            if (it->first==loading || it->second.root==loading) it=editing.erase(it);
            else {
                if (it->second.back==loading) it->second.back=it->second.root;
                ++it;
            }
        }
    },nullptr
};
