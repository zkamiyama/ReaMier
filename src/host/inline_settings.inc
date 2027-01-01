// SPDX-License-Identifier: GPL-3.0-or-later
// Included by host.cpp. Only the main thread reads the host or owns a draft.
namespace settings_ui {
using namespace reamier::host::inline_settings;

struct Request {
    ReaProject* project;
    std::uint64_t generation;
    int revision;
    std::string scope,token,form;
    Values selected;
    std::size_t count;
    std::function<void(ReaProject*,const Values&)> commit;
    bool inspector=false;
};
std::optional<Request> pending;
bool applying=false;

Values selection(ReaProject* p) {
    Values result;
    for(int i=0;i<CountSelectedMediaItems(p);++i) {
        auto* item=GetSelectedMediaItem(p,i);
        auto* take=GetActiveTake(item);
        result.push_back(item_text(item,"GUID")+(take?take_text(take,"GUID"):""));
    }
    for(int i=0;i<CountSelectedTracks(p);++i)
        result.push_back(guid(GetTrackGUID(GetSelectedTrack(p,i))));
    return result;
}
bool controls_open() {
    const char* value=GetExtState("ReaMier.UI","controls");
    return !audio_workspace && value && !std::strcmp(value,"1");
}
void show_inspector() {
    static int script=0;
    if(!script){
        const auto path=std::filesystem::u8path(GetResourcePath())/"UserPlugins"/"ReaMier"/"inline_settings.lua";
        script=AddRemoveReaScript(true,0,path.u8string().c_str(),true);
    }
    if(!script) {
        pending.reset();
        throw std::runtime_error("Install the matching ReaMier settings script.");
    }
    pending->inspector=true;
    Main_OnCommandEx(script,0,pending->project);
}
void offer(ReaProject* p,std::string title,const Fields& fields,
           std::function<void(ReaProject*,const Values&)> commit,bool popup=false) {
    // A template-local static would restart the sequence for each lambda type.
    static std::uint64_t serial=0;
    const auto next=next_token(serial);
    if(!next)throw std::runtime_error("No more settings tokens available");
    serial=next;
    const bool shown=pending && pending->inspector;
    pending=Request{p,native_tabs::load_generation,GetProjectStateChangeCount(p),active_scope(p),
        std::to_string(serial),describe(std::move(title),fields),selection(p),fields.size(),std::move(commit),shown};
    if(!shown && (popup || !controls_open()))show_inspector();
}

// No refresh suppression, transaction or selection pointers survive a deferred
// frame. Call only after every input and target has been validated.
template<class Edit>
void write_project(ReaProject* p,const char* name,Edit edit) {
    Undo_BeginBlock2(p);
    PreventUIRefresh(1);
    try {
        edit();
        capture_project(p);
    } catch(...) {
        PreventUIRefresh(-1);
        Undo_EndBlock2(p,name,UNDO_STATE_ALL);
        throw;
    }
    PreventUIRefresh(-1);
    Undo_EndBlock2(p,name,UNDO_STATE_ALL);
    TrackList_AdjustWindows(false);
    UpdateArrange();
}

std::string invoke(std::string_view op,std::string_view token,std::string_view wire) {
    if(!pending || applying || !worker)return {};
    auto& edit=*pending;
    if(op=="poll")return token==(edit.inspector?"inspector":"controls")?edit.token:"";
    if(token!=edit.token)return {};
    if(op=="cancel"){pending.reset();return {};}
    if(op=="open")return edit.form;
    if(op=="detach" && !edit.inspector){show_inspector();return {};}
    const bool switchTarget=op=="target" && edit.inspector &&
        edit.form.rfind("Composition settings\t",0)==0;
    if(op!="apply" && !switchTarget)return {};
    const auto values=decode(wire,switchTarget?1:edit.count);
    auto* p=EnumProjects(-1,nullptr,0);
    const bool current=p && p==edit.project && native_tabs::load_generation==edit.generation;
    const bool busy=GetCurrentProjectInLoadSave() || pending_render || in_native_render_command ||
                    (current && (GetPlayStateEx(p)&4));
    const bool unchanged=current && !busy && GetProjectStateChangeCount(p)==edit.revision &&
        active_scope(p)==edit.scope && selection(p)==edit.selected;
    if(!can_apply(token==edit.token,current,unchanged,!values.empty(),busy)) {
        if(busy)return "Wait for recording, loading or rendering to finish.";
        if(!current || !unchanged)return "Project or selection changed. Reopen this setting.";
        return "Invalid or oversized setting";
    }
    if(switchTarget){
        if(values[0].empty())return "Choose a composition.";
        composition(p,values[0],"composition");
        return {};
    }
    // Keep the callback alive even if an action is invoked by a nested event.
    auto commit=edit.commit;
    applying=true;
    try {commit(p,values);}
    catch(...){applying=false;throw;}
    applying=false;
    if(pending && pending->token==token)pending.reset();
    return {};
}
const char* api(const char* op,const char* token,const char* data) {
    static std::string result;
    if(!op || !token || !data)return "";
    try {result=invoke(op,token,data);}
    catch(const std::exception& e){result=e.what();}
    return result.c_str();
}
void* vararg(void** a,int n) {
    if(n!=3)return nullptr;
    return const_cast<char*>(api(static_cast<const char*>(a[0]),static_cast<const char*>(a[1]),static_cast<const char*>(a[2])));
}

std::string stored(ReaProject* p,const std::string& key,const char* fallback="") {
    char buf[4096]{};
    return GetProjExtState(p,"ReaMier",key.c_str(),buf,sizeof(buf))>0?buf:fallback;
}
int whole(const std::string& text,int maximum) {
    std::uint64_t result;
    if(!preview_fields::number(text,result) || result>std::uint64_t(maximum))
        throw std::runtime_error("Enter a valid whole number");
    return int(result);
}
std::string composition_id(ReaProject* p) {
    const auto items=video_selection(p);
    if(items.size()!=1)throw std::runtime_error("Select one composition");
    Clip clip;
    read_layer(clip,read_json(take_text(GetActiveTake(items.front()),layer_key)));
    if(clip.kind!=LayerKind::composition)throw std::runtime_error("Select a composition");
    return clip.source_id;
}

#include "composition_settings.inc"

bool open_action(ReaProject* p,const Action& action) {
    const auto command=action.command;
    const auto* name=action.label;
    if(command==Command::create_text) {
        if(!p || (GetPlayStateEx(p)&4) || pending_render || in_native_render_command ||
           GetCurrentProjectInLoadSave())return true;
        offer(p,"Create text layer",{{"Text","ReaMier"}},
            [name](ReaProject* p,const Values& fields) {
                if(fields[0].empty())throw std::runtime_error("Enter text for this layer.");
                const auto before=native_tabs::load_generation;
                const auto scope=active_scope(p);
                const auto revision=GetProjectStateChangeCount(p);
                const auto selected=selection(p);
                const auto& preset=graphics_presets[0];
                const auto recipe=prepare_graphic(preset,p,fields[0].c_str());
                if(p!=EnumProjects(-1,nullptr,0) || before!=native_tabs::load_generation)
                    throw std::runtime_error("Project changed. Reopen text layer.");
                const bool current=!GetCurrentProjectInLoadSave() && !pending_render && !in_native_render_command &&
                    revision==GetProjectStateChangeCount(p) && scope==active_scope(p) && selected==selection(p);
                if(!video::motion_insert("text",current,!recipe.empty(),GetPlayStateEx(p)&4))
                    throw std::runtime_error("Could not prepare this text layer.");
                write_project(p,name,[&]{create_layer(p,"text",false,0,recipe,preset.title);});
                if(!controls_open() && !audio_workspace) {
                    for(const auto& action:actions)
                        if(action.command==Command::effects && action.numeric)Main_OnCommandEx(action.numeric,0,p);
                }
            });
    } else if(command==Command::scale_ui) {
        offer(p,"Interface scale",{integer("Scale (%)",std::to_string(ui_scale),1,75,200)},
            [](ReaProject*,const Values& fields){
                const int next=appearance::parse_percent(fields[0].c_str());
                if(!next)throw std::runtime_error("Use 75–200% or 100% for system scale.");
                if(next==ui_scale)return;
                SetExtState(appearance::section,appearance::ui_scale_key,("1:"+std::to_string(next)).c_str(),true);
                ui_scale=next;
                rv::set_ui_scale(next);
            });
    } else if(command==Command::render_backend) {
        offer(p,"Rendering backend",{choice("Renderer",backend_name(worker->configuration().backend),{"auto","cpu","gpu"},true)},
            [](ReaProject*,const Values& fields){
                if(!set_renderer_backend(fields[0].c_str()))throw std::runtime_error("Choose auto, cpu or gpu");
            });
    } else if(command==Command::performance) {
        const auto cfg=worker->configuration();
        const auto old=host::preview_dialog(cfg);
        const int oldSync=stored_sync_ms();
        std::array<std::string_view,6> f{};
        if(!preview_fields::split(old,'|',f))throw std::runtime_error("Invalid saved preview options");
        const auto autoDisk=cfg.viewer_auto_bytes/preview_ram::GiB;
        offer(p,"Preview and memory  /  Auto disk "+studio_status::disk_size(cfg.viewer_auto_bytes),{
            {"RAM MiB / Auto",std::string(f[0]),"auto",{"32","0","999999",std::to_string(cfg.preview_bytes/preview_ram::MiB)}},
            {"Disk GiB / Auto",std::string(f[1]),"auto",{"1","0","",std::to_string(autoDisk)}},
            choice("LZ4",std::string(f[2]),{"Off","On"}),
            choice("Preview divisor",std::string(f[3]),{"1","2","3","4","8"},true),
            integer("GPU buffer MiB",std::string(f[4]),1,16,1024),
            {"Cache parent",std::string(f[5])},
            {"Video sync (ms)",std::to_string(oldSync),"int",{"1","-500","500","Global preview • + delay, - advance"}}},
            [old,oldSync](ReaProject*,const Values& values){
                auto cfg=worker->configuration();
                if(host::preview_dialog(cfg)!=old || stored_sync_ms()!=oldSync)
                    throw std::runtime_error("Preview options changed. Reopen settings.");
                int sync=0;
                if(!preview_sync::read_ms(values.back(),sync))
                    throw std::runtime_error("Video sync must be a whole number from -500 to 500 ms.");
                // Keep the five-field preference and cache path independent.
                // Changing only the clock must not reconfigure the renderer.
                std::string wire;
                for(std::size_t i=0;i+1<values.size();++i){if(i)wire+="|";wire+=values[i];}
                if(!host::read_preview_dialog(wire,cfg))
                    throw std::runtime_error("Check memory limits, divisor and absolute cache path or Default.");
                if(host::preview_dialog(cfg)!=old) {
                    configure_preview_quota(cfg);
                    worker->configure(cfg);
                    SetExtState("ReaMier","performance",host::preview_performance(cfg).c_str(),true);
                    SetExtState("ReaMier","viewer_cache_parent",cfg.viewer_cache_parent.c_str(),true);
                }
                if(sync!=oldSync)SetExtState("ReaMier","video_sync_offset_ms",std::to_string(sync).c_str(),true);
            });
    } else if(command==Command::video_size) {
        const auto [width,height]=composition_canvas(p);
        offer(p,"Video dimensions",{integer("Width (px)",std::to_string(width),1,1,8192),
                                     integer("Height (px)",std::to_string(height),1,1,8192)},
            [name](ReaProject* p,const Values& values){
                const int w=whole(values[0],8192),h=whole(values[1],8192);
                if(!canvas_fits(w,h,worker->configuration().backend!=RenderBackend::cpu))
                    throw std::runtime_error("Canvas exceeds the renderer limit.");
                write_project(p,name,[&]{
                    if(!set_video_size(p,w,h))throw std::runtime_error("Cannot set project video dimensions");
                });
            });
    } else if(command==Command::bake) {
        if(!active_scope(p).empty())throw std::runtime_error("Select a composition in Root");
        composition_id(p);
        offer(p,"Freeze composition  /  M includes export",{choice("Preview divisor","2",{"1","2","4","M"},true)},
            [name](ReaProject* p,const Values& fields){
                const auto& mode=fields[0];
                if(mode!="1" && mode!="2" && mode!="4" && mode!="M" && mode!="m")
                    throw std::runtime_error("Choose 1, 2, 4 or M");
                if(GetPlayStateEx(p)&1)throw std::runtime_error("Stop playback before pre-rendering");
                write_project(p,name,[&]{bake_selected(p,false,mode);});
            });
    } else if(command==Command::project_settings || command==Command::composition_settings ||
              command==Command::root_profile || command==Command::comp_profile || command==Command::ocio_settings) {
        auto id=active_scope(p);
        if(id.empty()) {
            const auto items=video_selection(p);
            if(items.size()==1) {
                const auto data=Json::parse(take_text(GetActiveTake(items.front()),layer_key),nullptr,false);
                if(data.is_object() && data.value("kind","")=="composition")id=data.value("source","");
            }
        }
        const bool local=command==Command::composition_settings || command==Command::comp_profile;
        composition(p,id,command==Command::ocio_settings?"display":local?"composition":"project");
    } else if(command==Command::feedback || command==Command::boundary_mode || command==Command::openfx) {
        const auto items=video_selection(p);
        if(items.empty())throw std::runtime_error("Select a Video item first");
        auto* take=GetActiveTake(items.front());
        if(command==Command::feedback) {
            const auto value=take_text(take,"P_EXT:ReaMier.feedback");
            offer(p,"Feedback  /  0 removes",{{"Decay",value.empty()?"0.5":value,"number",{"0.01","0","1"}}},
                [name](ReaProject* p,const Values& fields){
                    const auto d=number(fields[0],0,1);
                    const auto text=d?Json(d).dump():"";
                    write_project(p,name,[&]{
                        for(auto* item:video_selection(p))set_take_text(GetActiveTake(item),"P_EXT:ReaMier.feedback",text);
                    });
                });
        } else if(command==Command::boundary_mode) {
            for(auto* item:items)
                if(read_json(take_text(GetActiveTake(item),layer_key)).value("kind","")!="composition")
                    throw std::runtime_error("Select composition instances only");
            const auto mode=item_text(items.front(),"P_EXT:ReaMier.boundary");
            offer(p,"Instance color transform",{choice("Mode",mode.empty()?"0":mode,{"Auto","Color","View","Bypass"})},
                [name](ReaProject* p,const Values& fields){
                    const auto value=std::to_string(whole(fields[0],3));
                    write_project(p,name,[&]{
                        for(auto* item:video_selection(p))set_item_text(item,"P_EXT:ReaMier.boundary",value);
                    });
                });
        } else {
            const auto current=take_text(take,"P_EXT:ReaMier.openfx");
            auto services=Renderer().openfx_filters();
            Values names{"Remove filter"};
            std::string index=current.empty()?"0":"";
            for(const auto& service:services) {
                if(service==current)index=std::to_string(names.size());
                names.push_back(service.substr(7));
            }
            offer(p,services.empty()?"No OpenFX filters  /  0 removes":"OpenFX on selected takes",
                {choice("Filter",index,std::move(names))},
                [name,services=std::move(services)](ReaProject* p,const Values& fields){
                    const auto next=std::size_t(whole(fields[0],int(services.size())));
                    const auto id=select_plugin(services.size()+1,next,next<=services.size());
                    if(id>services.size())throw std::runtime_error("Invalid filter");
                    write_project(p,name,[&]{
                        for(auto* item:video_selection(p))set_take_text(GetActiveTake(item),"P_EXT:ReaMier.openfx",id?services[id-1]:"");
                    });
                });
        }
    } else if(command==Command::set_solid_color || command==Command::pick_solid) {
        const bool create=command==Command::pick_solid;
        char hex[7]="FFFFFF";
        if(!create){
            const auto items=video_selection(p);
            if(items.size()!=1)throw std::runtime_error("Select one solid");
            auto layer=read_json(take_text(GetActiveTake(items.front()),layer_key));
            if(layer.value("kind","")!="solid")throw std::runtime_error("Select a solid");
            std::snprintf(hex,sizeof(hex),"%06X",layer.value("rgb",0xffffffu)&0xffffffu);
        }
        offer(p,create?"Create solid":"Solid color",{{"RGB hex",hex,"hex"}},
            [name,create](ReaProject* p,const Values& values){
                auto hex=values[0];
                if(!hex.empty() && hex[0]=='#')hex.erase(0,1);
                if(hex.size()!=6 || hex.find_first_not_of("0123456789abcdefABCDEF")!=hex.npos)
                    throw std::runtime_error("Use six hex digits, for example FF8040");
                const int rgb=int(std::stoul(hex,nullptr,16));
                write_project(p,name,[&]{
                    if(create)create_layer(p,"solid",false,rgb);
                    else {
                        auto* take=GetActiveTake(video_selection(p).at(0));
                        auto layer=read_json(take_text(take,layer_key));
                        layer["rgb"]=rgb;
                        set_take_text(take,layer_key,layer.dump());
                    }
                });
            });
    } else if(command==Command::associate_video) {
        if(!CountSelectedMediaItems(p))throw std::runtime_error("Select the extracted audio items first");
        offer(p,"Associate original video",{{"Video file","","file"},{"Origin (s)","0","number",{"0.01","",""}}},
            [name](ReaProject* p,const Values& fields){
                if(fields[0].empty() || !std::filesystem::u8path(fields[0]).is_absolute())
                    throw std::runtime_error("Enter the absolute path to the source video.");
                const double origin=number(fields[1],-DBL_MAX,DBL_MAX);
                const auto ref=Json{{"schema",1},{"path",fields[0]},{"source_origin",origin}}.dump();
                write_project(p,name,[&]{
                    for(int i=0;i<CountSelectedMediaItems(p);++i)
                        if(auto* take=GetActiveTake(GetSelectedMediaItem(p,i)))set_take_text(take,"P_EXT:ReaMier.video_reference",ref);
                });
            });
    } else return false;
    return true;
}

void viewer(ReaProject* p,const rv::Settings& s,char field) {
    const auto token=rv::begin_display_edit();
    Fields fields;
    if(field=='o')fields={{"Config file",s.path,"file"},{"Display",s.display},{"View",s.view},{"Look",s.look}};
    else if(field=='e')fields={{"Exposure (EV)",std::to_string(s.exposure),"number",{"0.05","-24","24"}}};
    else fields={{"Gamma",std::to_string(s.gamma),"number",{"0.01","0.05","10"}}};
    offer(p,field=='o'?"Viewer OCIO  /  Leave path blank for sRGB":"Viewer",
        fields,[token,field](ReaProject*,const Values& fields){
            rv::Settings draft;
            if(field=='o'){
                draft.path=fields[0];draft.display=fields[1];
                draft.view=fields[2];draft.look=fields[3];
            }else if(field=='e')draft.exposure=float(number(fields[0],-24,24));
            else draft.gamma=float(number(fields[0],.05,10));
            if(!rv::apply_display(token,field,draft))throw std::runtime_error("Viewer changed. Reopen the setting.");
        });
}
}
