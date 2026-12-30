void composition_action(ReaProject* project,bool open) {
    const auto selected=video_selection(project);
    if (selected.size()!=1) throw std::runtime_error("Select one composition");
    auto* take=GetActiveTake(selected.front());
    auto data=read_json(take_text(take,layer_key));
    const auto source=data.value("source",std::string{});
    if (source.empty()) throw std::runtime_error("Select a composition");
    if (open) { open_source(project,source,item_text(selected.front(),"GUID")); return; }
    auto* root=project_root(project);
    if (!root) throw std::runtime_error("Root is closed");
    if (project!=root) flush_editors(root);
    const auto members=composition_tree(root,source);
    if (members.empty()) throw std::runtime_error("Composition is empty");
    TrackMap tracks;
    for (auto* member : members) {
        auto* origin=GetMediaItemTrack(member);
        if (project==root) tracks[origin]=origin;
        else for (int i=0;i<CountTracks(project);++i) {
            auto* track=GetTrack(project,i);
            if (track_text(track,"P_EXT:ReaMier.origin")==guid(GetTrackGUID(origin))) tracks[origin]=track;
        }
    }
    Copies copies;
    const auto id=new_id();
    copies.clone(members,source,id,tracks,true);
    data["source"]=id;
    set_take_text(take,layer_key,data.dump());
    copies.committed=true;
}

void insert_instance(ReaProject* tab,const Catalog& catalog,const std::string& source,int index,double time) {
    const auto& def=catalog.definitions.at(source);
    const auto owner=editing.count(tab) ? editing.at(tab).source : std::string{};
    if (!catalog.graph.can_insert(owner,source)) throw std::runtime_error("Composition cycle or nesting exceeds 32");
    if (!std::isfinite(time) || time<0 || !std::isfinite(def.duration) || def.duration<=0)
        throw std::runtime_error("Invalid composition timing");
    auto* track=index>0 ? GetTrack(tab,index-1) : GetSelectedTrack(tab,0);
    if (!index && (!track || !video_track(track))) {
        for (int i=0;i<CountTracks(tab);++i) if (video_track(GetTrack(tab,i))) { track=GetTrack(tab,i); break; }
    }
    if (index<0 || !track || !video_track(track)) throw std::runtime_error("Drop on a Video track");
    Json data{{"kind","composition"},{"source",source},{"start",def.start},{"duration",def.duration}};
    Undo_BeginBlock2(tab);
    auto* item=CreateNewMIDIItemInProj(track,time,time+def.duration,nullptr);
    try {
        auto* take=item ? GetActiveTake(item) : nullptr;
        if (!take) throw std::runtime_error("Cannot insert composition");
        SetMediaItemInfo_Value(item,"B_LOOPSRC",0);
        SetMediaItemInfo_Value(item,"C_BEATATTACHMODE",0);
        set_take_text(take,layer_key,data.dump());
        set_take_text(take,"P_NAME",def.name);
        SelectAllMediaItems(tab,false);
        SetMediaItemSelected(item,true);
        capture_project(tab);
    } catch (...) {
        if (item) DeleteTrackMediaItem(track,item);
        Undo_EndBlock2(tab,"Cancel insert",UNDO_STATE_ALL);
        throw;
    }
    Undo_EndBlock2(tab,"Insert composition instance",UNDO_STATE_ALL);
    UpdateArrange();
}

const char* project_command(const char* operation,const char* id,int index,double time) {
    static std::string result;
    result.clear();
    try {
        auto* tab=EnumProjects(-1,nullptr,0);
        auto* root=project_root(tab);
        if (!root || !operation || !id) throw std::runtime_error("No Root project");
        const std::string op=operation;
        if(op=="tablabels") result=native_tabs::choices(tab,root);
        else if(op=="switchtab") native_tabs::choose(id);
        else if(op=="tabs") {
            auto state=workspaces.find(root);
            for(int i=0;;++i) {
                auto* p=EnumProjects(i,nullptr,0);
                if(!p) break;
                if(project_root(p)!=root) continue;
                const bool locked=state!=workspaces.end() && state->second.viewer==p;
                result+=std::to_string(i)+"\t"+(locked?"1":"0")+"\t"+
                        (p==root?"@root":editing.at(p).source)+"\n";
            }
        } else if (op=="open") open_source(tab,id);
        else if (op=="sync") flush_editors(root);
        else {
            Catalog catalog;
            catalog.scan(root);
            if (op=="uses") {
                for (const auto& [owner,items] : catalog.members) for (auto* item : items) {
                    for (int k=0;k<CountTakes(item);++k) {
                        auto* take=GetTake(item,k);
                        if (!take) continue;
                        auto data=Json::parse(take_text(take,layer_key),nullptr,false);
                        if (!data.is_object() || data.value("kind","")!="composition" ||
                            data.value("source","")!=id) continue;
                        std::string name=owner.empty() ? "Root" : catalog.definitions.at(owner).name;
                        result+=name+" / "+std::to_string(GetMediaItemInfo_Value(item,"D_POSITION"))+
                            " s / Take "+std::to_string(k+1)+(take==GetActiveTake(item) ? " (active)" : "")+"\n";
                    }
                }
            } else if (op=="list") {
                for (auto& [key,def] : catalog.definitions) {
                    for (auto& ch : def.name) if (ch=='\t' || ch=='\n' || ch=='\r') ch=' ';
                    result+=key+"\t"+std::to_string(def.duration)+"\t"+std::to_string(def.uses)+"\t"+def.name+"\n";
                }
            } else if (op=="insert") {
                if (tab!=root) {
                    catalog.graph.replace(editing.at(tab).source,{});
                    catalog.scan(tab,editing.at(tab).source);
                }
                insert_instance(tab,catalog,id,index,time);
            } else throw std::runtime_error("Unknown project operation");
        }
    } catch (const std::exception& e) { result=e.what(); }
    return result.c_str();
}
void* root_vararg(void** args,int count) {
    return project_root(count ? static_cast<ReaProject*>(args[0]) : nullptr);
}
void* project_vararg(void** args,int count) {
    if (count!=4 || !args[3]) return nullptr;
    return const_cast<char*>(project_command(static_cast<const char*>(args[0]),static_cast<const char*>(args[1]),
        static_cast<int>(reinterpret_cast<intptr_t>(args[2])),*static_cast<double*>(args[3])));
}
