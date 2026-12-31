// SPDX-License-Identifier: GPL-3.0-or-later
// Included inside settings_ui. The edited composition can be a browser row
// or an inactive tab. Its definition, never its timeline selection, owns color.
using DefinitionSettings=reamier::host::composition_settings::Settings;

DefinitionSettings read_composition_settings(ReaProject* p,const std::string& id) {
    const auto [width,height]=composition_canvas(p);
    return {width,height,stored(p,"working."),stored(p,"ocio_config"),stored(p,"ocio_display"),
        stored(p,"ocio_view"),id.empty()?"":stored(p,"working."+id)};
}
void composition(ReaProject* p,std::string id,std::string page) {
    namespace policy=reamier::host::composition_settings;
    if(!worker || !p || EnumProjects(-1,nullptr,0)!=p || GetCurrentProjectInLoadSave() ||
       (GetPlayStateEx(p)&4) || pending_render || in_native_render_command)
        throw std::runtime_error("Wait for recording, loading or rendering to finish.");
    std::string name;
    int uses=0;
    double duration=0;
    if(!id.empty()) {
        Catalog catalog;
        catalog.scan(p);
        const auto def=catalog.definitions.find(id);
        if(def==catalog.definitions.end() || !single_line(id))
            throw std::runtime_error("Composition no longer exists.");
        name=def->second.name;
        for(char& c:name)if(c=='\t'||c=='\n'||c=='\r')c=' ';
        if(name.empty())name="Untitled";
        uses=def->second.uses;
        duration=def->second.duration;
    } else if(page=="composition")page="project";
    const auto initial=read_composition_settings(p,id);
    Working root,local;
    if((!initial.project.empty() && !parse_working(initial.project,root,true)) ||
       (!initial.composition.empty() && !parse_working(initial.composition,local)))
        throw std::runtime_error("Invalid working profile in this project.");
    std::ostringstream header;
    header.imbue(std::locale::classic());
    header<<"Composition settings\t"<<page<<'\t'<<name<<'\t'<<uses<<'\t'
          <<std::setprecision(6)<<TimeMap_curFrameRate(p,nullptr)<<'\t'<<duration;
    const auto profile_field=[](const char* label,const auto& codes,int index,bool project) {
        Values values(std::begin(codes),std::end(codes));
        if(project)values[0]="default";
        const auto current=values.at(index);
        return choice(label,current,std::move(values),true);
    };
    const auto epoch=workspaces[p].epoch;
    offer(p,header.str(),{
        integer("Width (px)",std::to_string(initial.width),1,1,8192),
        integer("Height (px)",std::to_string(initial.height),1,1,8192),
        profile_field("Bit Depth",depths,root.depth,true),
        profile_field("Working Color Space",spaces,root.space,true),
        {"OCIO Config",initial.config,"file"},{"Display",initial.display},{"View",initial.view},
        profile_field("Bit Depth",depths,local.depth,false),
        profile_field("Working Color Space",spaces,local.space,false)},
        [id,initial,epoch](ReaProject* p,const Values& fields){
            const bool target=!id.empty();
            if(!workspaces.count(p) || workspaces.at(p).epoch!=epoch ||
               !(read_composition_settings(p,id)==initial))
                throw std::runtime_error("Settings or tabs changed. Reopen the window.");
            if(target) {
                Catalog catalog;
                catalog.scan(p);
                if(!catalog.definitions.count(id))throw std::runtime_error("Composition no longer exists.");
            }
            DefinitionSettings next{whole(fields[0],8192),whole(fields[1],8192),
                policy::profile(fields[2],fields[3],true),fields[4],fields[5],fields[6],
                policy::profile(fields[7],fields[8],false)};
            if(initial.composition=="inherit,inherit" && next.composition.empty())
                next.composition=initial.composition;
            const bool valid=!initial.resize(next) ||
                canvas_fits(next.width,next.height,worker->configuration().backend!=RenderBackend::cpu);
            if(!policy::changed(initial,next,target,valid))return;
            const auto localKey="working."+id;
            write_project(p,"ReaMier: Project and composition settings",[&]{
                if(initial.resize(next) && !set_video_size(p,next.width,next.height))
                    throw std::runtime_error("Could not update the project canvas.");
                const auto set=[&](const char* key,const std::string& old,const std::string& value) {
                    if(old!=value)SetProjExtState(p,"ReaMier",key,value.c_str());
                };
                set("working.",initial.project,next.project);
                set("ocio_config",initial.config,next.config);
                set("ocio_display",initial.display,next.display);
                set("ocio_view",initial.view,next.view);
                if(target)set(localKey.c_str(),initial.composition,next.composition);
                MarkProjectDirty(p);
            });
        },true);
}
