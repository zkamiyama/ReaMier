// Composition IDs are local to a single RPP. UI scope never changes the host pointer.
bool project_open(ReaProject* project);
std::string new_id();
ReaProject* project_root(ReaProject* p) {
    return p?p:EnumProjects(-1,nullptr,0);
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
