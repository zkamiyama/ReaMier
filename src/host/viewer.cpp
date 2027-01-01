// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.hpp"
#include "ui_scale.hpp"
#include "viewer_archive.hpp"
#include "viewer_disk_store.hpp"
#include "viewer_disk_key.hpp"
#include "command_log.hpp"
#include "viewer_decode_trace.hpp"
#include "viewer_perf_export.hpp"
#include "viewer_requests.hpp"
#include "viewer_refresh.hpp"
#include "viewer_viewport.hpp"
#include "static_spans.hpp"
#include "system_memory.hpp"
#include "viewer_idle_resources.hpp"
#include "viewer_pipeline.hpp"
#include "viewer_idle_reuse.hpp"
#include "reamier/idle_policy.hpp"
#include "reamier/transport_policy.hpp"
#include "reamier/native_coverage.hpp"
#include "ruler_coverage.hpp"
#include "reamier/raw_policy.hpp"
#include <cstdlib>
#include <limits>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <cctype>
#include <tuple>
#ifdef REAMIER_VIEWER_OCIO
#include <OpenColorIO/OpenColorIO.h>
#endif
#if defined(_WIN32) && defined(REAMIER_VIEWER_VK)
#include <dwmapi.h>
#endif
namespace rv {
using namespace reamier;
namespace {
using Snapshot=std::shared_ptr<const host::PreparedProject>;
perf::Capture trace;
// Virtual Transform is an insertion at the end of this owner's stack.
// Bind only within the current composition and only while it is absent.
struct TransformTarget {
    gizmo::Frame frame;
    std::string type,id;
    bool insert=false;
};
// Map final canvas coordinates back to the selected effect output.
std::optional<Affine> guideMatrix(const host::PreparedProject& project,Time time,const std::string& id,
                                  const Scene* preview=nullptr,TransformTarget* target=nullptr) {
    const auto& scene=preview?*preview:project.scene;
    ParameterEvaluator automation=[&](const std::string& fx,const std::string& key,Time t)->std::optional<double> {
        if(preview && preview->animation)return preview->animation(fx,key,t);
        for(const auto& value:project.automation)
            if(value.effect_id==fx && value.parameter_id==key) return value.sample(t.to_double()*scene.frame_rate.to_double());
        return {};
    };
    Affine result=identity_affine;
    const auto divider=id.find('|');
    const bool insert=target && divider!=std::string::npos && id.substr(divider)=="|@transform";
    auto scan=[&](const std::vector<Effect>& effects,bool active,const std::string& owner,
                  const char* kind,const std::string& key) {
        bool hasTransform=false;
        for(const auto& fx:effects) {
            hasTransform|=fx.service=="reamier.transform";
            if(!fx.enabled)continue;
            if(!active && fx.id==id) {
                if(target) {
                    if(fx.service!="reamier.transform")return false;
                    auto evaluated=evaluate_effect(fx,time,automation);
                    const auto value=[&](const char* name,double init=0.) {
                        auto it=evaluated.parameters.find(name);
                        return it==evaluated.parameters.end()?init:it->second;
                    };
                    target->frame.values={value("translate_x"),value("translate_y"),
                        value("scale_x",1),value("scale_y",1),value("rotation_degrees")};
                    target->type=kind;target->id=key;
                }
                active=true;
            } else if(active && fx.service=="reamier.transform")
                result=compose(result,transform_matrix(evaluate_effect(fx,time,automation)));
        }
        if(!active && insert && !hasTransform && !owner.empty() &&
           owner.size()==divider && id.compare(0,divider,owner)==0) {
            target->insert=true;target->type=kind;target->id=key;
            return true;
        }
        return active;
    };
    for(const auto& track:scene.tracks) {
        if(!track.enabled) continue;
        bool found=false;
        for(const auto& clip:track.clips) {
            if(clip.owner!=scene.bake_owner || !clip.enabled || !clip.range.contains(time) || !scan(clip.effects,false,clip.take_id,"clip",clip.id)) continue;
            if(clip.kind!=LayerKind::adjustment) result=compose(result,parent_matrix(scene,clip,time,automation));
            found=true;
            break;
        }
        if(!scan(track.effects,found,track.id,"track",track.id)) continue;
        auto parent=track.folder;
        for(int depth=0;!parent.empty();++depth) {
            if(depth>=48) return {};
            auto it=std::find_if(scene.tracks.begin(),scene.tracks.end(),[&](const auto& t){return t.id==parent;});
            if(it==scene.tracks.end() || !it->enabled) return {};
            scan(it->effects,true,it->id,"track",it->id);
            parent=it->folder;
        }
        return result;
    }
    return {};
}
std::optional<TransformTarget> transformTarget(const host::PreparedProject& project,Time time,
                                                const std::string& stage,const Scene* preview=nullptr) {
    TransformTarget target;
    const auto matrix=guideMatrix(project,time,stage,preview,&target);
    if(!matrix)return {};
    target.frame.canvas=inverse(*matrix);
    return target;
}
struct Image {
    int w=0,h=0,space=0;
    std::vector<float> data;
    Pixel at(int x,int y)const{
        if(!inside(0,w,x) || !inside(0,h,y)) return {};
        auto p=data.data()+4*(size_t(y)*w+x);
        return {p[0],p[1],p[2],p[3]};
    }
};
struct ColorDisplay {
#ifdef REAMIER_VIEWER_OCIO
    OCIO_NAMESPACE::ConstCPUProcessorRcPtr cpu;
#endif
    float gain=1;
    bool ocio=false;
    explicit ColorDisplay(const Settings& s){
        gain=std::exp2(s.exposure);
        ocio=!s.raw && !s.path.empty() && s.channel!=4;
        if(!ocio) return;
#ifdef REAMIER_VIEWER_OCIO
        namespace OC=OCIO_NAMESPACE;
        auto cfg=OC::Config::CreateFromFile(s.path.c_str());
        auto group=OC::GroupTransform::Create();
        if(!s.look.empty()){
            auto look=OC::LookTransform::Create();
            look->setSrc("ACEScg");look->setDst("ACEScg");look->setLooks(s.look.c_str());
            group->appendTransform(look);
        }
        auto view=OC::DisplayViewTransform::Create();
        view->setSrc("ACEScg");view->setDisplay(s.display.c_str());view->setView(s.view.c_str());
        if(!s.look.empty()) view->setLooksBypass(true);
        group->appendTransform(view);
        cpu=cfg->getProcessor(group)->getDefaultCPUProcessor();
#else
        throw std::runtime_error("OpenColorIO is unavailable in this build");
#endif
    }
    unsigned color(Pixel p,int space,const Settings& s,bool diff,bool check=false)const{
        if(s.channel==4) {
            const unsigned a=unsigned(255*grade(p[3],1)+.5f);
            return a*0x10101;
        }
        const float alpha=diff?1.f:p[3];
        if(!(alpha>0)) return 0;
        float rgb[3]={p[0]/alpha,p[1]/alpha,p[2]/alpha};
        if(!s.raw) convert_rgb(rgb,space,ocio?4:2);
        for(auto& x:rgb)x*=gain;
#ifdef REAMIER_VIEWER_OCIO
        if(cpu)cpu->applyRGB(rgb);
#endif
        if(!s.raw && !ocio)convert_rgb(rgb,2,1);
        if(check && (!std::isfinite(rgb[0]) || !std::isfinite(rgb[1]) || !std::isfinite(rgb[2])))
            throw std::runtime_error("Nonfinite display RGB");
        auto q=channel({rgb[0],rgb[1],rgb[2],alpha},s.channel);
        unsigned out=0;
        for(int i=0;i<3;i++)out=(out<<8)|unsigned(grade(q[i],s.gamma)*std::clamp(alpha,0.f,1.f)*255+.5f);
        return out;
    }
};
// Published only with the matching finished render. The editor and Viewer
// use the very same CPU processor, including the loaded config/LUT revision.
struct DisplayChips {
    std::shared_ptr<const ColorDisplay> processor;
    Settings settings;
    int workingSpace=0;
    bool direct=false;
};
namespace clog=reamier::host::command_log;
const char* safe_backend(const std::string& raw) {
    if(raw=="cpu") return "Slang CPU";
    if(raw=="vulkan-hardware") return "hardware Vulkan";
    if(raw=="vulkan-software") return "software Vulkan";
    return "backend not reported";
}
// Keep one bounded measurement of the second interval. GPU timing ends at
// native queue presentation, CPU timing at handoff to the REAPER timer.
struct LapStats {
    std::uint64_t fill_ns=0,first_ns=0,fill_decodes=0,fill_composes=0,decodes=0,composes=0;
    std::uint64_t gpu=0,ram=0,drops=0,raw_hits=0,held=0,groups=0,stages=0,strips=0;
    std::vector<std::uint64_t> service;
    std::string preparation() const {
        std::ostringstream out;
        out<<"fill_ns="<<fill_ns<<" first_handoff_ns="<<first_ns
           <<" fill_decodes="<<fill_decodes<<" fill_composes="<<fill_composes<<" static_frames="<<held<<" raw_hits="<<raw_hits
           <<" groups="<<groups<<" stages="<<stages<<" strips="<<strips;
        return out.str();
    }
    std::string replay() const {
        const auto pct=[&](unsigned percent) {
            return service.empty()?0:service[(percent*service.size()+99)/100-1];
        };
        std::ostringstream out;
        out<<"lap=2 service_ns p50="<<pct(50)<<" p95="<<pct(95)<<" p99="<<pct(99)
           <<" VRAM="<<gpu<<" RAM="<<ram<<" drops="<<drops<<" decodes="<<decodes<<" composes="<<composes;
        return out.str();
    }
    std::string summary() const {return preparation()+" "+replay();}
};
struct Progress {
    enum class Stage { filling,looping,failed };
    Stage stage=Stage::filling;
    ram::Report report;
    ram::Saved canvas;
    std::uint64_t loaded=0,shown=0,skipped=0;
    ram::Index index=0;
    std::uint64_t fill_ns=0,gpu_hits=0,ram_hits=0;
    perf::Nanoseconds presented=0;
    perf::Clock::time_point expires{};
    bool retry_cpu=false;
    std::shared_ptr<const LapStats> second;
    std::string error;
};
// The REAPER timer never joins a renderer or waits for the playback clock.
struct PreviewJob {
    ram::Range range;
    // Keep the original user action as the time origin across a CPU retry.
    perf::Clock::time_point begin=perf::Clock::now();
    // The selected range is immutable after submission.
    std::mutex gate;
    Progress state;
    void send(const Progress& next) {
        std::lock_guard<std::mutex> hold(gate);
        state=next;
    }
    bool read(Progress& out) {
        std::unique_lock<std::mutex> hold(gate,std::try_to_lock);
        if(!hold)return false;
        out=state;return true;
    }
};
struct IdleBank;
struct Result {
    std::vector<unsigned> pixels;
    std::optional<Guide> projected;
    std::shared_ptr<Image> image;
    bool gpu=false, surface_attempt=false,ram_replay=false,packed=false;
    RendererDiagnostics diagnostic;
    decode_trace::Work decode;
    DisplayChips chips;
    CompletedPreview completed;
    ram::Report report;
    ram::Saved cached;
    std::uint64_t groups=0,stages=0,strips=0;
    bool display_hit=false,composed=false,raw_hit=false,idle_hit=false;
    ram::Index stable_after=0;
    std::shared_ptr<const std::vector<resident::Source>> display_sources{};
};
struct Transport;
// Worker-private, prepared once for an uninterrupted gesture at one time.
// Neither the UI nor a cache may retain a pointer into this mutable scene.
struct ScrubScene {
    Scene scene;
    Time sampleTime{};
    double* parameter=nullptr;
    double* second=nullptr;
    void prepare(const Scrub& input,Time time) {
        sampleTime=time;
        const bool point=bool(input.motion);
        auto bind=[&](auto& effects) {
            if(input.insert)effects.push_back(*input.insert);
            for(auto& fx:effects)if(fx.id==input.effect) {
                if(point) {
                    if(!fx.enabled)continue;
                    // A keyed path stores vertex fields in structured frames.
                    // Evaluate it only in the private preview at this time.
                    if(fx.frames && input.key.rfind("vertex_",0)==0)
                        fx=evaluate_effect(fx,time,{});
                    const auto& other=input.motion->fields[1].key;
                    if(!other.empty())second=&fx.parameters.at(other);
                }
                parameter=&fx.parameters.at(input.key);
                return true;
            }
            return false;
        };
        for(auto& track:scene.tracks) {
            if(point && !track.enabled)continue;
            const bool search=point && !input.insert;
            if((search || (input.type=="track" && track.id==input.id)) && bind(track.effects))return;
            if(search || input.type=="clip")for(auto& clip:track.clips) {
                if(clip.owner!=scene.bake_owner || (!search && clip.id!=input.id) ||
                   (point && (!clip.enabled || !clip.range.contains(time))))continue;
                if(bind(clip.effects))return;
            }
        }
        throw std::runtime_error("Missing scrub target");
    }
};
struct Work {
    Snapshot snap;
    Time time;
    RendererOptions options;
    Target target;
    Settings settings;
    std::shared_ptr<Image> b;
    requests::Stamp stamp;
    perf::Row trace;
    bool force_readback=false;
    decode_trace::Work previous_decode;
    void* root=nullptr;
    void* project=nullptr;
    bool locked=false;
    std::uint64_t coverage_epoch=0;
    // Enabled only for an explicit preview and stopped seeks in its scope.
    bool display_cache=false;
    std::shared_ptr<PreviewJob> job;
    bool replay_only=false;
    ram::Bytes reserve_bytes=0;
    bool allow_raw=true;
    std::shared_ptr<IdleBank> bank{};
    std::shared_ptr<ram::Entry> filling{};
    bool idle_cpu=false;
    std::shared_ptr<Transport> transport{};
    std::shared_ptr<Scrub> scrub{};
    double scalar=0,second=0;
    bool continuous=false;
    std::shared_ptr<ScrubScene> prepared{};
    std::shared_ptr<const drag::Projection> projection{};
    int render_width() const {return preview_extent(snap->scene.width,settings.renderStep);}
    int render_height() const {return preview_extent(snap->scene.height,settings.renderStep);}
};
struct Done {
    Snapshot snap;
    Time time;
    requests::Stamp stamp;
    perf::Row trace;
    Result result;
    std::exception_ptr error;
    bool cancelled=false,busy=false,readback_retry=false;
    bool scrub_end=false,scrub_failed=false;
    std::optional<Work> fallback;
};
using WorkerReply=std::variant<requests::ClockEnd,Done>;
// Ignore offline paths; these already do not drive Viewer presentation.
bool same_options(const RendererOptions& a,const RendererOptions& b) {
    return a.backend==b.backend && a.allow_software_vulkan==b.allow_software_vulkan &&
        a.software_only==b.software_only && a.tile_rows==b.tile_rows &&
        a.buffer_limit==b.buffer_limit && a.preview_bytes==b.preview_bytes && a.preview_quota==b.preview_quota && a.heap_quota==b.heap_quota &&
        a.checkpoint_directory==b.checkpoint_directory && disk::same(a,b) &&
        a.auto_preview_ram==b.auto_preview_ram && a.compress_preview==b.compress_preview && a.preview_divisor==b.preview_divisor &&
        a.workers==b.workers && a.parallel_bytes==b.parallel_bytes;
}
bool native_surface(const Snapshot& snap,const Settings& s,const RendererOptions& opts,bool readback=false) {
    const bool neutral=!s.raw && s.path.empty() && snap->scene.ocio_config.empty() &&
        !s.exposure && s.gamma==1 &&
        snap->scene.profile(snap->scene.bake_owner).space!=4;
    return !readback && direct(!s.channel,!s.mode,neutral,s.inspect) && opts.backend!=RenderBackend::cpu;
}
struct ViewerCancelled {};
struct RawSourceChanged : ViewerCancelled {};
struct ViewerLeaseBusy {};
struct PreviewFull {};
struct PreviewSurfaceUnavailable {};
bool history_enabled() {
    const auto* value=std::getenv("REAMIER_VIEWER_GPU_HISTORY");
    return value && std::string_view(value)=="1";
}
bool ram_history_enabled() {
    const auto* value=std::getenv("REAMIER_VIEWER_RAM_HISTORY");
    return value && std::string_view(value)=="1";
}
// The index (exact rational composition time) varies inside one namespace.
// Hold neither the snapshot nor the reference frame alive just for a key.
auto display_settings(const Settings& s) {
    return std::tie(s.overlayId,s.overlayMode,s.path,s.display,s.view,s.look,s.exposure,s.gamma,
        s.channel,s.mode,s.colorRevision,s.wipe,s.zoom,s.overscan,s.panX,s.panY,s.roi,s.inspect,
        s.raw,s.checker,s.resolution,s.step,s.renderStep,s.x0,s.y0,s.x1,s.y1);
}
struct DisplayContext {
    std::weak_ptr<const host::PreparedProject> snapshot;
    std::weak_ptr<Image> reference;
    std::uint64_t revision=0;
    void* root=nullptr;void* project=nullptr;void* platform=nullptr;
    uintptr_t canvas=0;
    int w=0,h=0,width=0,height=0;
    bool locked=false,display_cache=false,idle_cpu=false;
    RendererOptions options;
    Settings settings;
    Time rate{};
    std::string owner,viewed_source,config,view,display_name;
    bool placebo=false;
    bool matches(const Work& work,bool same_snapshot=true,bool same_mode=true) const {
        const auto& scene=work.snap->scene;
        const auto& target=work.target;
        return (!same_snapshot || (snapshot.lock()==work.snap && revision==work.snap->revision)) &&
            root==work.root && project==work.project && locked==work.locked &&
            platform==target.platform && canvas==target.canvas && w==target.w && h==target.h &&
            width==scene.width && height==scene.height && rate==scene.frame_rate && owner==scene.bake_owner &&
            viewed_source==scene.viewed_source && config==scene.ocio_config && view==scene.ocio_view && display_name==scene.ocio_display &&
            placebo==scene.placebo_finish &&
            (!same_mode || display_cache==work.display_cache) && idle_cpu==work.idle_cpu && display_settings(settings)==display_settings(work.settings) &&
            !reference.owner_before(work.b) && !work.b.owner_before(reference) && same_options(options,work.options);
    }
    void assign(const Work& work) {
        snapshot=work.snap;revision=work.snap->revision;reference=work.b;
        root=work.root;project=work.project;locked=work.locked;
        platform=work.target.platform;canvas=work.target.canvas;w=work.target.w;h=work.target.h;
        width=work.snap->scene.width;height=work.snap->scene.height;rate=work.snap->scene.frame_rate;
        config=work.snap->scene.ocio_config;view=work.snap->scene.ocio_view;
        display_name=work.snap->scene.ocio_display;placebo=work.snap->scene.placebo_finish;
        viewed_source=work.snap->scene.viewed_source;owner=work.snap->scene.bake_owner;
        settings=work.settings;options=work.options;display_cache=work.display_cache;idle_cpu=work.idle_cpu;
    }
};
// The background renderer never takes the foreground device, presentation
// lease or queue. Only completed, quota-charged display bytes cross threads.
// UI reads immutable intervals. Foreground misses instead of waiting.
struct IdleBank {
    using Sources=std::vector<resident::Source>;
    std::mutex lock;
    ram::Cache frames;
    DisplayContext key;
    Snapshot previous;
    std::shared_ptr<const Sources> stamps;
    std::uint64_t epoch=0;
    void reset() {
        frames.clear();previous.reset();stamps.reset();epoch=0;
    }
    void release() {
        std::lock_guard<std::mutex> hold(lock);
        reset();
    }
    struct Read {
        ram::Saved entry;
        std::shared_ptr<const Sources> sources;
        bool valid(const Snapshot& snap) const {
            return sources && (sources->empty() ? snap->scene.media.empty() :
                resident::sources(*snap)==*sources);
        }
    };
    Read find(const Work& w,ram::Index frame) {
        std::unique_lock<std::mutex> hold(lock,std::try_to_lock);
        if(!hold || !epoch || epoch!=w.coverage_epoch || !key.matches(w))return {};
        return {frames.lookup(frame),stamps};
    }
};
struct ResidentContext : DisplayContext {
    std::optional<std::vector<resident::Source>> stamps;
    bool unsafe=false,reopen=false,active=false;
    std::uint64_t epoch=0,coverage_epoch=0;
    bool validate(const Snapshot& snap) {
        try {
            auto now=resident::sources(*snap);
            if(!now || (stamps && *stamps!=*now)) {
                unsafe=true;
                // If a previously certified stand-in changed (including an
                // inode replacement with the same mtime), drop the old
                // decoder too before asking the normal renderer to retry.
                reopen=reopen || bool(stamps);
            } else if(!stamps)stamps=std::move(now);
        } catch(...) {unsafe=true;} // optional result, not a render error
        if(unsafe)active=false;
        return !unsafe;
    }
    std::uint64_t scope(const Work& w,bool eligible) {
        if(!eligible) {active=false;return 0;}
        if(snapshot.lock()!=w.snap || revision!=w.snap->revision || display_cache!=w.display_cache ||
           config!=w.snap->scene.ocio_config || placebo!=w.snap->scene.placebo_finish) {
            // A decoder retirement from the last request survives a change
            // of mode or snapshot until Engine::draw actually reopens it.
            stamps.reset();unsafe=false;active=false;
            if(!resident::predictable(*w.snap,w.display_cache))unsafe=true;
        }
        if(unsafe || !validate(w.snap) || epoch==std::numeric_limits<std::uint64_t>::max())return 0;
        if(!active || coverage_epoch!=w.coverage_epoch || !matches(w)) {
            ++epoch;active=true;
            assign(w);coverage_epoch=w.coverage_epoch;
        }
        return epoch;
    }
};
struct Engine {
    explicit Engine(bool enabled=history_enabled(),bool ram=ram_history_enabled(),
                    std::shared_ptr<native_coverage::Mailbox> coverage={}):
        enable_history(enabled || ram),enable_ram_history(ram),coverage(std::move(coverage)){}
    bool enable_history=false,enable_ram_history=false;
    std::shared_ptr<native_coverage::Mailbox> coverage;
    ResidentContext resident;
    host::spans::Context spans;
    ram::Cache display_frames;
    std::uint64_t display_scope=0;
    ram::Archive archive;
    std::unique_ptr<Renderer> renderer;
    std::shared_ptr<Image> cache;
    Snapshot previous;
    Time previousTime{};
    std::shared_ptr<const ColorDisplay> display;
    std::vector<int> display_indices;
    Settings last;
    RendererOptions rendererOptions;
    static bool wsi_cacheable(const Work& w) {
        return w.root && w.project && w.target.canvas && w.target.w>0 && w.target.h>0 &&
            w.target.guide.points.empty() && !w.settings.overlayMode && w.settings.overlayId.empty();
    }
    Result draw(const Work& work,requests::Admission& admission){
        const auto& snap=work.snap;
        const auto& target=work.target;
        const auto& s=work.settings;
        const auto& b=work.b;
        const auto ticket=work.stamp;
        const auto time=work.time;
        auto opts=work.options;
        const auto cancelled=[&]{return !admission.current(ticket) || (work.scrub && !work.scrub->fresh());};
        const auto stop=[&]{if(cancelled()) throw ViewerCancelled{};};
        stop();
        perf::Scope worker(perf::Stage::worker);
        Result result;
        if(!snap->error.empty()) throw std::runtime_error(snap->error);
        host::sample_preview_ram(opts.preview_quota);
        stop();
        bool surface=native_surface(snap,s,opts,work.force_readback);
        const auto clear_coverage=[&](native_coverage::State state=native_coverage::State::unavailable){
            if(coverage && work.coverage_epoch)coverage->clear(work.coverage_epoch,state);
        };
        if(renderer && renderer->preview_busy()) throw ViewerLeaseBusy{};
        const auto init=[&] {
            perf::Scope setup(perf::Stage::renderer_init);
            clear_coverage(native_coverage::State::waiting);
            auto live=opts;live.viewer_surface=true;live.viewer_ram_history=enable_ram_history;
            live.viewer_coverage=coverage;
            live.checkpoint_directory.clear();
            renderer=std::make_unique<Renderer>(live);
            rendererOptions=opts;resident.active=false;
            cache.reset();
        };
        if(!renderer || !same_options(opts,rendererOptions))init();
        const auto grid=time*snap->scene.frame_rate;
        IdleBank::Read idle;
        if(work.bank && !work.display_cache && !work.force_readback && !work.filling &&
           grid.denominator()==1 && work.coverage_epoch && opts.preview_quota && opts.preview_quota->limit(ram::tier)) {
            // The first ordinary request after a manual loop may inherit
            // that loop's finished images. No duplicate pixel allocation.
            if(display_scope && resident.display_cache && resident.stamps && resident.active &&
               resident.matches(work,true,false) && resident.validate(snap)) {
                auto& bank=*work.bank;
                std::lock_guard<std::mutex> guard(bank.lock);
                bank.reset();bank.frames.swap(display_frames);
                bank.frames.rebind(work.coverage_epoch,opts.preview_quota,[](auto,auto){return true;});
                bank.key.assign(work);bank.previous=snap;bank.epoch=work.coverage_epoch;
                bank.stamps=std::make_shared<const IdleBank::Sources>(*resident.stamps);
                result.report=bank.frames.inventory();
            }
            idle=work.bank->find(work,grid.floor());
            if(idle.entry && work.idle_cpu)surface=false;
            if(idle.entry && !idle.valid(snap)) {
                work.bank->release();idle={};init();
            }
        }
        const bool display8=work.display_cache && !work.force_readback && work.coverage_epoch &&
            opts.preview_quota && opts.preview_quota->limit(ram::tier);
        auto scope=resident.scope(work,!work.scrub && (display8 || (enable_history && surface)) && wsi_cacheable(work));
        if(std::exchange(resident.reopen,false)) {init();scope=0;}
        auto history=surface?scope:0;
        const auto display_epoch=display8 && scope?work.coverage_epoch:0;
        if(display_scope!=scope) {
            display_frames.clear();archive.configure(0,{},0,false);
            cache.reset();previous.reset();display_scope=scope;
        }
        display_frames.scope(display_epoch,opts.preview_quota);
        if(work.job && work.bank && !work.replay_only && display_epoch) {
            auto& bank=*work.bank;
            std::lock_guard<std::mutex> guard(bank.lock);
            if(bank.epoch && bank.key.matches(work,true,false) && bank.stamps && resident.stamps &&
               *bank.stamps==*resident.stamps) {
                display_frames.swap(bank.frames);
                display_frames.rebind(display_epoch,opts.preview_quota,[](auto,auto){return true;});
            }
            if(bank.epoch)bank.reset();
        }
        const auto disk=disk_shares(opts.disk_bytes,!opts.checkpoint_directory.empty()).viewer;
        // Divide a manual Viewer allowance between temporary and persistent
        // history. Auto reserves its own idle budget and leaves this at zero.
        const auto temporary=opts.checkpoint_directory.empty()?disk:disk-rv::disk::budget(false,disk,0,0);
        archive.configure(display_epoch,opts.preview_quota,temporary,opts.compress_preview);
        if(!history)clear_coverage();
        const auto n=display_epoch?time*snap->scene.frame_rate:Time(0);
        const auto index=n.floor();
        ram::Saved hit;
        std::shared_ptr<ram::Entry> saving;
        std::shared_ptr<const Frame> older;
        if(display_epoch && n.denominator()==1) {
            hit=display_frames.lookup(index);
            if(!hit && !work.replay_only && surface)older=archive.find(index,work.job!=nullptr);
            if(!hit && !work.replay_only) {
                try {
                    saving=display_frames.reserve(surface?work.render_width():target.w,surface?work.render_height():target.h,
                        work.job?work.job->range.first:-1,index,
                        [&](ram::Index key,ram::Saved old){archive.offer(key,std::move(old));});
                } catch(const std::bad_alloc&) {}
            }
        }
        if(idle.entry && idle_policy::hit(grid.denominator()==1,idle.entry->epoch==work.coverage_epoch,
                idle.entry->valid(),!cancelled()))hit=idle.entry;
        if(hit && !surface && hit->canvas.empty())hit.reset();
        if(hit && surface && hit->gpu.rgba.empty())hit.reset();
        if(work.replay_only && !hit)throw std::runtime_error("RAM preview evicted");
        if(work.job && !hit && !saving) {
            if(!display_epoch || n.denominator()!=1)throw std::runtime_error("RAM preview unavailable for this view");
            throw PreviewFull{};
        }
        // A logical span may have a single display image. RAW working-space
        // reuse also applies to ordinary playback and inspected frames.
        host::spans::Plan plan{};
        if(!work.replay_only && (!hit || work.job) && !s.overlayMode && s.overlayId.empty()) {
            const auto frame=time*snap->scene.frame_rate;
            if(frame.denominator()==1 && frame>=0 && frame<1000000000000LL)
                plan=spans.plan(snap,frame.floor(),work.render_width(),work.render_height(),true,
                                scope,scope?&resident.stamps:nullptr,bool(work.scrub));
            if(work.scrub && !work.scrub->navigation() && plan.graph) {
                auto graph=std::make_shared<raw::Graph>(*plan.graph);
                graph->interactive=true;
                graph->animated.insert(work.scrub->effect);
                plan.graph=std::move(graph);
            }
        }
        if(plan.reopen) {
            // Retire the warm decoder before a cancelled transfer can
            // return control to the next request with the new stamps.
            init();
            if(display_epoch){display_frames.clear();resident.active=false;throw ViewerCancelled{};}
        }
        result.stable_after=plan.after;
        const auto save=[&] {
            if(hit && hit==idle.entry) {
                stop();
                if(!idle.valid(snap)) {
                    result.completed={};work.bank->release();renderer.reset();cache.reset();
                    throw RawSourceChanged{};
                }
                result.cached=hit;result.idle_hit=true;result.display_sources=idle.sources;
                result.surface_attempt=surface || work.idle_cpu;
            }
            if(!display_epoch)return;
            const bool live=!cancelled() && (!ticket.playing || perf::ns()<=ticket.deadline);
            if(!live || !resident.validate(snap) || cancelled() ||
               (ticket.playing && perf::ns()>ticket.deadline)) {
                if(!resident.active){display_frames.clear();clear_coverage();}
                throw ViewerCancelled{};
            }
            const auto after=work.job && plan.after>index ?
                std::min(plan.after,work.job->range.first+ram::Index(work.job->range.count)):index+1;
            if(hit && after>index+1)display_frames.extend(index,after,hit);
            if(saving && saving->valid() && display_frames.commit(index,saving,live,true,after)) {
                hit=saving;
                if(!work.job && archive.enabled()) {
                    const auto keep=std::max<ram::Bytes>(1,(opts.preview_quota->limit(ram::tier)*2/3)/saving->charge.bytes());
                    auto [key,retired]=display_frames.retire(keep);
                    if(retired)archive.offer(key,std::move(retired));
                }
            }
            result.report=display_frames.inventory();
            result.cached=hit;
        };
        // Establish a fresh baseline on the actual renderer selected for
        // this request. Its cached pixels and lifetime counters outlive tabs.
        result.diagnostic=renderer->diagnostics();
        auto observe=[&] {
            auto next=renderer->diagnostics();
            result.decode.add(result.diagnostic.cpu_decode_frames,next.cpu_decode_frames,
                              result.diagnostic.gpu_decode_jobs,next.gpu_decode_jobs);
            result.decode.original=decode_trace::sum(result.decode.original,
                decode_trace::delta(result.diagnostic.original_decode_frames,next.original_decode_frames));
            result.groups=decode_trace::delta(result.diagnostic.raw_group_hits,next.raw_group_hits);
            result.stages=decode_trace::delta(result.diagnostic.raw_stage_hits,next.raw_stage_hits);
            result.strips=decode_trace::delta(result.diagnostic.raw_tile_hits,next.raw_tile_hits);
            result.raw_hit=next.static_prefix_hits>result.diagnostic.static_prefix_hits ||
                next.gpu_static_prefix_hits>result.diagnostic.gpu_static_prefix_hits ||
                result.groups || result.stages || result.strips;
            result.diagnostic=std::move(next);
        };
        if(!surface && (hit || (saving && archive.restore_canvas(index,bool(work.job),*saving)))) {
            save();
            if(!result.cached)throw PreviewFull{};
            result.display_hit=true;
            result.chips={display,s,snap->scene.profile(snap->scene.bake_owner).space,false};
            return result;
        }
        ScrubScene local;
        auto& prepared=work.prepared?*work.prepared:local;
        auto& scene=prepared.scene;
        const bool changesScene=scrub_policy::transient_frame(bool(work.scrub),
                                                              work.scrub && work.scrub->navigation());
        const bool initialize=!prepared.parameter || !scrub_policy::may_retain_scene(
            scene.snapshot==snap,prepared.sampleTime==time,changesScene);
        if(initialize) {
            prepared.parameter=prepared.second=nullptr;
            scene=snap->scene;
            scene.width=work.render_width();scene.height=work.render_height();
        }
        const auto original_cancel=snap->scene.cancelled;
        scene.cancelled=[&admission,ticket,original_cancel,input=work.scrub]{
            return !admission.current(ticket) || (input && !input->fresh()) || (original_cancel && original_cancel());
        };
        if(work.filling)scene.speculative=true;
        scene.snapshot=snap;scene.preview_history=true;scene.placebo_finish=false;
        // A whole output captured for the loop already skips the subsequent
        // frames, so don't duplicate it in a much larger RAW scratch buffer.
        const bool reuse=work.allow_raw && !(work.job && plan.after>index+1);
        scene.static_prefix=reuse?plan.raw:nullptr;
        scene.raw_graph=reuse?plan.graph:nullptr;
        const bool validate_raw=scene.static_prefix || (scene.raw_graph && !scene.raw_graph->media.empty());
        if(ticket.playing && !hit && !older) {
            scene.playback_clock=admission.clock();
            scene.playback_epoch=ticket.epoch;
        }
        scene.preview_coverage_epoch=history?work.coverage_epoch:0;
        scene.float_baked=snap->preview_float;scene.baked=snap->preview_bake;
        double fps=scene.frame_rate.to_double();
        scene.animation=[snap,fps,input=work.scrub](const std::string& id,const std::string& name,Time t)->std::optional<double>{
            if(input && input->effect==id && input->edits(name))return std::nullopt;
            for(auto& a:snap->automation) if(a.effect_id==id && a.parameter_id==name) return a.sample(t.to_double()*fps);
            return std::nullopt;
        };
        auto apply=[&](auto& effects){
            for(auto& fx:effects) for(auto& a:snap->automation) if(a.effect_id==fx.id)
                if(auto v=a.sample(time.to_double()*fps)) fx.parameters[a.parameter_id]=*v;
        };
        if(initialize) {
            perf::Scope prepare(perf::Stage::scene_prepare);
            for(auto& track:scene.tracks){
                apply(track.effects);
                for(auto& c:track.clips) if(c.owner==scene.bake_owner && c.range.contains(time)) apply(c.effects);
            }
            if(changesScene)prepared.prepare(*work.scrub,time);
        }
        if(changesScene) {
            *prepared.parameter=work.scalar;
            if(prepared.second)*prepared.second=work.second;
            // Exact bits separate temporal checkpoints. Display history and
            // prefix keys tied only to the original snapshot stay disabled.
            scene.automation_key=snap->scene.automation_key+"|scrub|"+work.scrub->effect+"|"+work.scrub->key;
            scene.automation_key.append(reinterpret_cast<const char*>(&work.scalar),sizeof(work.scalar));
            if(prepared.second) {
                scene.automation_key+="|"+work.scrub->motion->fields[1].key;
                scene.automation_key.append(reinterpret_cast<const char*>(&work.second),sizeof(work.second));
            }
        }
        if(work.projection) {
            // A numeric edit can move the indicated point itself or a
            // transform downstream of it. Project from the same private
            // scene as the pixels. A singular transform hides the handles.
            const auto& p=*work.projection;
            auto& guide=result.projected.emplace();
            try {
                View view{target.w,target.h,scene.width,scene.height,s.zoom,s.panX,s.panY,s.overscan};
                if(p.transform) {
                    if(auto stage=transformTarget(*snap,time,p.effect,&scene))guide=stage->frame.project(view);
                } else if(const auto matrix=guideMatrix(*snap,time,p.effect,&scene)) {
                    const auto canvas=inverse(*matrix);
                    guide.shape=target.guide.shape;guide.order=target.guide.order;
                    for(size_t i=0;i<p.coords.size();++i) {
                        auto uv=p.coords[i];
                        if(work.scrub && !work.scrub->motion && work.scrub->effect==p.effect && i<p.fields.size())
                            drag::rebase(uv,p.fields[i],work.scrub->key,work.scalar);
                        const auto q=map_handle(canvas,uv.first,uv.second,view.iw,view.ih);
                        guide.points.push_back(view.screen(q.first,q.second));
                        if(changesScene && work.scrub->motion && i==work.scrub->motion->slot &&
                           i<target.guide.points.size())guide.points.back()=target.guide.points[i];
                    }
                }
            } catch(const std::invalid_argument&){guide.points.clear();}
        }
        if(surface){
            result.surface_attempt=true;
            scene.preview_overlay_id=s.overlayId;
            scene.preview_overlay_mode=s.overlayMode;
            DisplayTransfer bytes{};
            if(work.continuous || (ticket.playing && (work.scrub || work.projection)))bytes.packed=true;
            if(display_epoch) {
                bytes.replay=hit?&hit->gpu:older.get();
                bytes.packed=true;bytes.reserve_bytes=work.reserve_bytes;
                bytes.require_copy=bool(work.job);
                if(saving && !older)bytes.capture=&saving->gpu;
                if(older && saving) {
                    try {saving->gpu.rgba=older->rgba;}catch(const std::bad_alloc&){saving.reset();}
                }
            }
            if(work.filling) {
                bytes.capture=&work.filling->gpu;bytes.packed=true;bytes.require_copy=true;
            } else if(idle.entry && hit) {
                bytes.replay=&hit->gpu;bytes.packed=true;
            }
            const auto attempts=result.diagnostic.gpu_attempts;
            const auto sample=hit?frame_time(hit->first,scene.frame_rate):time;
            result.completed=renderer->complete_preview(scene,sample,history,enable_ram_history && !ticket.playing,bytes);
            if(!scope && validate_raw && !spans.valid(*snap)) {
                result.completed={};renderer.reset();throw RawSourceChanged{};
            }
            // Preserve the identities from *before* the render. A replacement
            // may race the transfer fence or the UI accepting a stopped lease.
            if(work.scrub && validate_raw)result.display_sources=spans.verified_sources();
            if(history && !resident.validate(snap) && resident.reopen){
                clear_coverage();
                display_frames.clear();hit.reset();saving.reset();
                if(display_epoch)throw ViewerCancelled{};
                resident.reopen=false;history=0;scene.preview_coverage_epoch=0;
                // Retire scratch/resident lease before a device/decoder
                // change. One normal retry; the unsafe snapshot won't
                // retain history again, even if the path still resolves.
                result.completed={};
                stop();
                observe();
                init();
                result.diagnostic=renderer->diagnostics();
                scene.static_prefix.reset();scene.raw_graph.reset();
                result.completed=renderer->complete_preview(scene,time);
            }
            observe();
            if(display_epoch && attempts && (result.diagnostic.gpu_attempts!=attempts || !result.diagnostic.gpu_available)) {
                clear_coverage();display_frames.clear();resident.active=false;
                archive.configure(0,{},0,false);
                if(work.job)throw PreviewSurfaceUnavailable{};
                saving.reset();hit.reset();history=0;
            }
            if(result.completed) {
                result.composed=!result.completed.replayed() && result.diagnostic.gpu_dispatches!=0;
                result.display_hit=result.completed.replayed();
                save();
                if(history && !resident.unsafe && coverage && !cancelled())coverage->approve(work.coverage_epoch);
                else if(!history || resident.unsafe)clear_coverage();
                cache.reset();previous.reset();
                result.chips={std::make_shared<ColorDisplay>(s),s,scene.profile(scene.bake_owner).space,true};
                return result; // No WSI calls under the renderer or compositor lock.
            }
        }
        if(surface) {
            if(work.job || work.filling || work.continuous)throw PreviewSurfaceUnavailable{};
            hit.reset();saving.reset();
        }
        clear_coverage();
        result.surface_attempt=result.surface_attempt || work.force_readback;
        stop();
        if(ticket.playing && perf::ns()>ticket.deadline)
            throw ViewerCancelled{};
        if(!cache || cache->w!=scene.width || cache->h!=scene.height || !scrub_policy::reuse_image(snap==previous,time==previousTime,changesScene)){
            auto a=std::make_shared<Image>();
            a->w=scene.width;a->h=scene.height;a->space=scene.profile(scene.bake_owner).space;
            scene.capture=[a](std::vector<float> pixels){a->data=std::move(pixels);};
            renderer->render(scene,time);
            // A scoped draw must invalidate the resident epoch through
            // save() so its stopped request can be reissued without history.
            if(!scope && validate_raw && !spans.valid(*snap)) {
                renderer.reset();cache.reset();throw RawSourceChanged{};
            }
            result.composed=true;
            observe();
            if(a->data.size()!=size_t(a->w)*a->h*4) throw std::runtime_error("No working-space pixels");
            previous=changesScene?Snapshot{}:snap;previousTime=time;cache=std::move(a);
        }
        auto& a=*cache;
        result.image=cache;
        if(s.mode && (!b || b->w!=a.w || b->h!=a.h || b->space!=a.space))
            throw std::runtime_error("Capture B again at the same dimensions and working space");
        perf::Scope display_work(perf::Stage::display_cpu);
        if(!display || s.path!=last.path || s.display!=last.display || s.view!=last.view ||
            s.look!=last.look || s.raw!=last.raw || s.exposure!=last.exposure || s.channel!=last.channel ||
            s.colorRevision!=last.colorRevision){
            display=std::make_shared<ColorDisplay>(s);last=s;
        }
        result.chips={display,s,a.space,false};
        View view{target.w,target.h,snap->scene.width,snap->scene.height,s.zoom,s.panX,s.panY,s.overscan};
        result.pixels.resize(size_t(view.w)*view.h,0x121417);
        int cut=int(s.wipe*view.w);
        // The transform is separable. Rebuild both axes once per draw using
        // the same half-open ROI and pixel-center rounding as the GPU path.
        display_indices.resize(size_t(view.w)+view.h);
        viewport::indices(display_indices.data(),view,s.roi,s.x0,s.y0,s.x1,s.y1,s.step,s.renderStep);
        for(int y=0;y<view.h;y++)for(int x=0;x<view.w;x++){
            const int u=display_indices[x],v=display_indices[view.w+y];
            if(u<0 || v<0)continue;
            auto& out=result.pixels[size_t(y)*view.w+x];
            int k=side(s.mode,x,cut);
            auto pixel=select(k,a.at(u,v),k?b->at(u,v):Pixel{});
            out=display->color(pixel,a.space,s,k==2);
            out=viewport::composite(out,pixel[3],s.checker && s.channel!=4 && k!=2,x,y);
            if(s.mode==2 && x==cut)out=0xffba45;
        }
        stop();
        if(work.filling)work.filling->canvas=std::move(result.pixels);
        if(!surface && saving) {
            try {saving->canvas=result.pixels;}catch(const std::bad_alloc&){saving.reset();}
        }
        if(!surface)save();
        const auto& markers=result.projected?*result.projected:target.guide;
        markers.paintColor(view.w,view.h,[&](int left,int top,int right,int bottom,unsigned ink){
            for(int y=top;y<bottom;++y) for(int x=left;x<right;++x)
                result.pixels[size_t(y)*view.w+x]=ink;
        });
        return result;
    }
};
void add_phases(perf::Row& row,const perf::Values& extra) noexcept {
    for(std::size_t i=0;i<extra.size();++i){
        row.phases[i].wall_ns+=extra[i].wall_ns;
        row.phases[i].count+=extra[i].count;
    }
}
Done render_work(Engine& engine,Work req,requests::Admission& admission) noexcept {
    Done done;done.snap=req.snap;done.time=req.time;done.stamp=req.stamp;done.trace=req.trace;
    req.target.viewport=req.settings;
    const bool measured=done.trace.ticket.id!=0;
    std::optional<perf::Sample> sample;
    if(measured){
        sample.emplace();
        if(!done.trace.begin)done.trace.begin=perf::ns();
    }
    {
        perf::Binding bind(sample?&*sample:nullptr);
        try {
            try {done.result=engine.draw(req,admission);}
            catch(const RawSourceChanged&) {
                // No display epoch owns this read. Retry only the current
                // stopped request, with a fresh decoder and no RAW lookup.
                if(!raw_policy::retry(req.allow_raw,req.stamp.playing,admission.current(req.stamp)))throw;
                req.allow_raw=false;
                req.display_cache=false;
                done.result=engine.draw(req,admission);
            }
        }
        catch(const ViewerCancelled&) {
            // An external replacement can invalidate just this result while
            // the stopped caret is still current. Reissue it once through
            // the normal renderer with the unsafe cache scope disabled.
            done.busy=req.display_cache && !req.stamp.playing && admission.current(req.stamp) &&
                      engine.resident.unsafe;
            done.cancelled=!done.busy;
        }
        catch(const ViewerLeaseBusy&) {done.busy=true;}
        catch(const RenderError& e) {done.cancelled=e.code()==RenderErrorCode::cancelled;done.error=std::current_exception();}
        catch(...) {done.error=std::current_exception();}
    }
    if(measured){
        done.trace.finished=perf::ns();
        const auto& r=done.result;
        done.trace.decodes=r.decode.original+r.decode.cpu+r.decode.gpu;
        done.trace.composes=r.composed;
        done.trace.resident_viewer_hit=done.result.completed.replayed() || done.result.idle_hit;
        add_phases(done.trace,sample->read());
    }
    if(req.force_readback && !done.busy){
        done.result.decode.original=decode_trace::sum(req.previous_decode.original,done.result.decode.original);
        done.result.decode.cpu=decode_trace::sum(req.previous_decode.cpu,done.result.decode.cpu);
        done.result.decode.gpu=decode_trace::sum(req.previous_decode.gpu,done.result.decode.gpu);
    }
    if(done.result.projected)req.target.guide=std::move(*done.result.projected);
    if(done.result.completed || (done.busy && req.force_readback))
        done.fallback.emplace(std::move(req));
    return done;
}
// A private high resolution wait on Windows avoids changing system timer
// resolution. Never busy-wait. Short slices bound cancellation latency.
struct TransportWait {
#ifdef _WIN32
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,0x2,TIMER_MODIFY_STATE|SYNCHRONIZE);
    perf::Nanoseconds armed=0,overshoot=0;
    ~TransportWait(){if(timer)CloseHandle(timer);}
#endif
    void pause(perf::Nanoseconds remaining) {
        const auto ns=std::min<perf::Nanoseconds>(remaining,4'000'000);
#ifdef _WIN32
        LARGE_INTEGER interval;
        armed=0;
        interval.QuadPart=-LONGLONG((ns+99)/100);
        if(timer && SetWaitableTimer(timer,&interval,0,nullptr,nullptr,FALSE)) {
            WaitForSingleObject(timer,8);return;
        }
#endif
        std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
    }
    bool hold(requests::Admission& gate,requests::Stamp stamp,PhaseGuard phase,
              perf::Nanoseconds slot,perf::Nanoseconds refresh,perf::Nanoseconds ready) {
        auto target=slot;
#ifdef _WIN32
        // Learn only from waits on the private high-resolution timer.
        // A late decode, late transfer or expired gate is not timer jitter.
        if(timer)target=transport_policy::wake_target(slot,refresh,overshoot);
#else
        (void)refresh;
        (void)ready;
#endif
        if(!await_slot(gate,stamp,target,perf::ns,
                       [&](auto ns){wait_for_slot(target,ns);},phase))return false;
#ifdef _WIN32
        if(timer && refresh && ready<target)
            overshoot=transport_policy::wake_estimate(overshoot,perf::ns()-target);
#endif
        return true;
    }
    void wait_for_slot(perf::Nanoseconds slot,perf::Nanoseconds remaining) {
#ifdef _WIN32
        // Arm the final wake once. Rechecking cancellation every four
        // milliseconds must not defer that wake if a slice runs late.
        if(timer) {
            const auto now=perf::ns();
            if(now>=slot)return;
            const auto delay=transport_policy::arm_slot(armed,slot,now);
            if(delay){
                LARGE_INTEGER interval;
                interval.QuadPart=-LONGLONG(delay/100+(delay%100!=0));
                armed=SetWaitableTimer(timer,&interval,0,nullptr,nullptr,FALSE)?slot:0;
            }
            if(armed){
                const auto result=WaitForSingleObject(timer,4);
                if(result==WAIT_TIMEOUT)return;
                armed=0;
                if(result==WAIT_OBJECT_0)return;
            }
        }
#else
        (void)slot;
#endif
        pause(remaining);
    }
};

Done present_work(Done done,requests::Admission& admission,TransportWait* wait=nullptr,
                  PhaseGuard phase={},bool aligned=false) noexcept {
    auto& r=done.result;
    const auto stamp=done.stamp;
    const auto input=done.fallback->scrub;
    const auto expired=[&]{return !admission.current(stamp) || !phase.current() || (input && !input->fresh()) ||
        (stamp.playing && perf::ns()>stamp.deadline);};
    std::optional<perf::Sample> sample;
    if(done.trace.ticket.id) sample.emplace();
    {
        perf::Binding bind(sample?&*sample:nullptr);
        if(!expired()){
            if(sample)done.trace.present_begin=perf::ns();
            perf::Scope display_call(perf::Stage::direct_present_api);
            // The lease releases immediately after transfer completion, even
            // if swapchain presentation fails. It does not escape this worker.
            try {
                r.ram_replay=r.completed.replayed_from_ram();
                r.gpu=std::move(r.completed).consume([&](VulkanPreview view,int w,int h){
                    r.packed=view.packed_rgba8;
                    return present(done.fallback->target,view,w,h,[&]{
                        // This callback runs after the Vulkan transfer fence.
                        // Wait only on the renderer worker. Recheck sources
                        // and epoch after waiting, immediately before queuing.
                        if(sample || (wait && done.trace.slot))done.trace.transfer_ready=perf::ns();
                        if(wait && done.trace.slot &&
                           !wait->hold(admission,stamp,phase,done.trace.slot,
                                       aligned?done.trace.refresh:0,done.trace.transfer_ready))return false;
                        // A stopped native lease may have waited for a UI tick.
                        const bool same=!r.display_sources || r.display_sources->empty() ||
                            resident::sources(*done.snap)==*r.display_sources;
                        if(input) {
                            if(!scrub_policy::can_show(admission.current(stamp),input->fresh(),
                                                      same,view.buffer!=nullptr))return false;
                        } else if(!same)return false;
                        const auto queued=perf::ns();
                        if(!admission.commit(stamp,queued) || !phase.current())return false;
                        if(sample)done.trace.queue_begin=queued;
                        return true;
                    });
                });
            } catch (...) { r.gpu=false; }
        }
        r.completed={};
    }
    done.trace.direct_api_ok=r.gpu;
    // Preserve the actual handoff time even outside a bounded CSV capture.
    if((stamp.playing && r.gpu) || done.trace.present_begin)done.trace.present_end=perf::ns();
    if(sample)add_phases(done.trace,sample->read());
    done.cancelled=!r.gpu && expired();
    done.readback_retry=!r.gpu && !done.cancelled;
    if(done.readback_retry){
        // The native buffer is display-referred. It does not provide the FP32
        // working pixels and color processor required by the existing fallback.
        done.fallback->force_readback=true;
        done.fallback->previous_decode=r.decode;
        done.fallback->trace=done.trace;
    } else done.fallback.reset();
    return done;
}
// Render on the existing Viewer worker. A GPU lease lasts for one transfer,
// and only the most recent CPU image can cross the timer boundary.
void run_preview(Engine& engine,Work& work,requests::Admission& gate) {
    const auto& job=work.job;
    const auto requested=job->range;
    const auto rate=work.snap->scene.frame_rate;
    const auto quota=work.options.preview_quota;
    const auto live=[&]{return gate.current(work.stamp);};
    Progress p;
    const auto begin=job->begin;
    host::sample_preview_ram(quota);
    const bool surface=native_surface(work.snap,work.settings,work.options);
    const auto pixels=surface?ram::Bytes(work.render_width())*work.render_height():
                              ram::Bytes(work.target.w)*work.target.h;
    const auto wanted=ram::capacity(std::min(requested.count,ram::Cache::max_entries),pixels,
                                    quota?quota->limit(ram::tier):0);
    LapStats stats;
    const auto at=[&](ram::Index index) {
        work.time=frame_time(index,rate);
        auto result=engine.draw(work,gate);
        if(!live())throw ViewerCancelled{};
        if(!result.report || !result.cached)throw PreviewFull{};
        return result;
    };
    ram::Bytes images=0;
    while(live() && p.loaded<requested.count && images<wanted) {
        try {
            // On UMA an optional duplicate in Vulkan must not displace a
            // display frame that would otherwise fit in this selection.
            work.reserve_bytes=(std::min(wanted-images,requested.count-p.loaded)-1)*pixels*4;
            auto result=at(requested.first+ram::Index(p.loaded));
            p.report=result.report;
            stats.fill_decodes+=result.decode.original+result.decode.cpu;
            stats.fill_composes+=result.composed;
            stats.raw_hits+=result.raw_hit;
            stats.groups+=result.groups;stats.stages+=result.stages;stats.strips+=result.strips;
            const auto ready=ram::contiguous(*p.report,requested);
            if(ready<=p.loaded)throw PreviewFull{};
            stats.held+=ready-p.loaded-1;
            p.loaded=ready;++images;
            job->send(p);
        } catch(const PreviewFull&) {break;}
    }
    if(!live())return;
    p.report=engine.display_frames.inventory();
    p.loaded=std::min(p.loaded,ram::contiguous(*p.report,requested));
    if(!p.loaded)throw std::runtime_error("No complete frame fits in preview RAM");
    auto start=perf::Clock::now();
    stats.fill_ns=p.fill_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(start-begin).count();
    p.stage=Progress::Stage::looping;
    work.replay_only=true;work.reserve_bytes=0;
    const auto fps=rate.to_double();
    std::uint64_t next=0;
    while(live()) {
        const auto now=perf::Clock::now();
        const auto slot=std::uint64_t(std::chrono::duration<double>(now-start).count()*fps);
        if(slot<next) {
            // Cancellation never waits for an entire (possibly very long) frame.
            const auto due=start+std::chrono::duration_cast<perf::Clock::duration>(std::chrono::duration<double>(next/fps));
            std::this_thread::sleep_until(std::min(due,now+std::chrono::milliseconds(2)));
            continue;
        }
        if(!p.second && slot>=2*p.loaded) {
            stats.drops=p.loaded-stats.gpu-stats.ram;
            std::sort(stats.service.begin(),stats.service.end());
            p.second=std::make_shared<LapStats>(std::move(stats));
            job->send(p);
        }
        const bool second=slot>=p.loaded && slot<2*p.loaded;
        p.skipped+=slot-next;
        next=slot+1;
        p.index=ram::loop(requested.first,p.loaded,slot);
        const auto expires=start+std::chrono::duration_cast<perf::Clock::duration>(std::chrono::duration<double>(next/fps));
        auto result=at(p.index);
        if(second) {
            stats.decodes+=result.decode.original+result.decode.cpu;
            stats.composes+=result.composed;
        }
        if(!result.display_hit || !result.report->current || !quota->limit(ram::tier))
            throw std::runtime_error("RAM preview invalidated");
        p.expires=expires;
        const bool from_ram=!result.completed || result.completed.replayed_from_ram();
        if(result.completed) {
            const auto allow=[&] {
                // Prime WSI before starting the paced clock. A late but still
                // current frame can finish, then skip missed clock positions.
                return live() && quota->limit(ram::tier) && result.report->current &&
                    engine.resident.validate(work.snap) && gate.commit(work.stamp,perf::ns());
            };
            const bool ok=std::move(result.completed).consume([&](VulkanPreview view,int w,int h) {
                return live() && present(work.target,view,w,h,allow);
            });
            if(!live())return;
            if(!engine.resident.active)throw ViewerCancelled{};
            if(!ok)throw PreviewSurfaceUnavailable{};
            if(from_ram)++p.ram_hits;else ++p.gpu_hits;
        } else {
            p.canvas=std::move(result.cached);
            ++p.ram_hits;
        }
        const auto end=perf::Clock::now();
        if(!p.shown) {
            start=end;
            stats.first_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(end-begin).count();
            p.expires=end+std::chrono::duration_cast<perf::Clock::duration>(std::chrono::duration<double>(1/fps));
        }
        if(second) {
            (from_ram?stats.ram:stats.gpu)++;
            if(stats.service.size()<ram::Cache::max_entries)
                stats.service.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end-now).count());
        }
        p.presented=perf::ns();
        ++p.shown;
        job->send(p);
    }
}

Done preview_work(Engine& engine,Work& work,requests::Admission& gate) noexcept {
    Done done;
    done.stamp=work.stamp;done.cancelled=true;
    Progress failure;
    failure.stage=Progress::Stage::failed;
    try {
        run_preview(engine,work,gate);
        return done;
    } catch(const PreviewSurfaceUnavailable&) {
        failure.error="Direct display unavailable";
        failure.retry_cpu=true;
    } catch(const std::exception& e) {
        failure.error=e.what();
    } catch(...) {
        failure.error="RAM preview invalidated";
    }
    if(gate.current(work.stamp)) {
        engine.display_frames.clear();engine.resident.active=false;engine.archive.configure(0,{},0,false);
        if(engine.coverage)engine.coverage->clear(work.coverage_epoch,native_coverage::State::unavailable);
        work.job->send(failure);
    }
    return done;
}
// A UI namespace, independent of the presentation ticket epoch (ordinary
// seeks invalidate tickets but must not hide committed frames of this scope).
std::uint64_t next_coverage_epoch=0;
struct CoverageContext : DisplayContext {
    std::uint64_t epoch=0;
    void reset(){epoch=0;}
    void update(const Work& work,bool eligible) {
        if(!eligible){reset();return;}
        if(epoch && matches(work))return;
        if(next_coverage_epoch==std::numeric_limits<std::uint64_t>::max()){reset();return;}
        assign(work);epoch=++next_coverage_epoch;
    }
};
#include "viewer_idle_disk.inc"
#include "viewer_idle.inc"
double sample_scalar(const std::shared_ptr<Scrub>& input) {
    // A long host update can leave WM_MOUSEMOVE queued across a
    // refresh. During a verified capture sample the pointer at draw
    // time, without messaging REAPER or extending the gesture.
#ifdef _WIN32
    const bool held=input->captured.load() && (GetAsyncKeyState(VK_LBUTTON)&0x8000);
    return input->sample(held,[&](int& x,bool& ctrl,bool& shift){
        POINT point{};
        if(!GetCursorPos(&point))return false;
        const auto keys=input->modifiers.load();
        x=point.x;ctrl=(keys&1)!=0;shift=(keys&2)!=0;
        return true;
    });
#else
    return input->value.load();
#endif
}
drag::Sample sample_pointer(const drag::Motion& motion);

// Read the latest value at the time of this audio frame. A stationary
// pointer never suppresses the next video frame. A moving parent changes
// the inverse mapping of the drag, including while the mouse is still.
bool play_input(Work& work) {
    const auto& input=work.scrub;
    if(!input)return true;
    if(!input->fresh())return false;
    if(!input->motion) {
        work.scalar=sample_scalar(input);
        return std::isfinite(work.scalar);
    }
    const auto& m=*input->motion;
    auto p=sample_pointer(m);
    if(input->navigation()) {
        p.apply(work.settings);
    } else {
        if(!p.valid)return false;
        const auto local=guideMatrix(*work.snap,work.time,input->effect);
        if(!local)return false;
        p=m.at(p.mx,p.my,&*local);
        if(!p.valid)return false;
        work.scalar=p.x;work.second=p.y;
    }
    m.project(p,work.target.guide);
    return true;
}
#include "viewer_transport.inc"
#include "viewer_drag_worker.inc"
// One producer, one latest value, at most one outstanding GPU lease. During
// a drag a newer value does not cancel work already in flight (starvation).
// A different gesture, target or snapshot always revokes the entire lease.
Done run_scrub(Engine& engine,Work& work,requests::Admission& gate,TransportLog* log=nullptr) noexcept {
    Done end;
    end.stamp=work.stamp;end.cancelled=true;end.scrub_end=true;
    try {
        const auto& input=work.scrub;
        work.continuous=true;
        work.target.interactive=true;
        work.prepared=std::make_shared<ScrubScene>();
        TransportWait wait;
        const auto pulse=DisplayPulse::read(work.target);
        const auto period=pulse.interval ? std::max<perf::Nanoseconds>(8'333'333,pulse.interval) : 16'666'667;
        // DWM can report either adjacent vblank. Start slightly before
        // it to keep typical UHD submissions away from the compositor's
        // latch. All waiting stays outside host callbacks and GPU locks.
        auto due=scrub_policy::phase(perf::ns(),pulse.vblank,pulse.interval);
        std::optional<double> last;
        std::optional<std::pair<int,int>> position;
        bool initial=true;
        while(due && gate.current(work.stamp) && input->fresh()) {
            const auto now=perf::ns();
            if(scrub_policy::wait_for_sample(initial,now,due)){wait.pause(due-now);continue;}
            initial=false;
            const auto value=sample_scalar(input);
            if(!std::isfinite(value))break;
            due=scrub_policy::advance(now,due,period);
            auto sampledPosition=position;
            if(input->motion && !input->navigation()) {
                const auto p=sample_pointer(*input->motion);
                const auto xy=std::make_pair(p.mx,p.my);
                if(!p.valid || position==xy)continue;
                sampledPosition=xy;
                input->motion->project(p,work.target.guide);
                work.scalar=p.x;work.second=p.y;
            } else {
                if(last==value)continue;
                work.scalar=value;
            }
            work.trace.submitted=now;
            work.trace.sequence=input->shown.load()+1;
            work.trace.refresh=pulse.interval;
            auto frame=render_work(engine,work,gate);
            if(frame.busy)continue;
            if(!frame.result.completed) {
                end.scrub_failed=!frame.cancelled;
                break;
            }
            if(input->navigation()) {
                work.target.viewport=work.settings;
                end.scrub_failed=!navigate(frame,work,gate,log,wait,due,period);
                break;
            }
            frame=present_work(std::move(frame),gate);
            if(!frame.result.gpu) {
                end.scrub_failed=!frame.cancelled;
                break;
            }
            last=value;
            position=sampledPosition;
            if(log) {
                auto& row=frame.trace;
                row.route=frame.result.diagnostic.active_backend=="vulkan-software"?
                    perf::Route::vulkan_software:perf::Route::vulkan_hardware;
                row.surface_attempt=true;
                // A full instrumentation ring must not delay live interaction.
                log->push({row,false,frame.result.packed});
            }
            ++input->shown;
        }
    } catch(...) {end.scrub_failed=true;}
    return end;
}

// Pixel-space transforms, baked and nested scenes must keep their input
// geometry. They use the same grid after composition. Inspect always reads
// original pixels. This decision is memoized per immutable snapshot.
bool reduced_scene(const host::PreparedProject& project) {
    if(project.preview_float || project.preview_bake)return false;
    const auto safe=[](const auto& effects) {
        for(const auto& fx:effects)
            if(fx.enabled && fx.service!="reamier.opacity" && fx.service!="reamier.brightness" &&
               fx.service!="reamier.time_remap")return false;
        return true;
    };
    for(const auto& track:project.scene.tracks) {
        if(!safe(track.effects))return false;
        for(const auto& c:track.clips)
            if((c.kind!=LayerKind::media && c.kind!=LayerKind::solid) || c.fit==FitMode::original ||
               !c.parent.empty() || !c.parent_keys.empty() || !safe(c.effects))return false;
    }
    return true;
}
struct Session {
    std::weak_ptr<const host::PreparedProject> scaleSnapshot;
    bool scalable=false;
    std::uint64_t displayEdit=0;
    PipelineStatus pipelines;
    IdleController idle;
    ram::Report idle_report;
    std::uint64_t idle_hits=0,idle_decodes=0,idle_composes=0;
    std::uint64_t play_hits=0,play_misses=0;

    int scope_status=-1, presented=-1;
    bool last_surface_fallback=false, have_decode=false, have_gpu_decode=false, have_failure=false,last_ram_replay=false;
    bool have_original_decode=false, have_playback_buffer=false, last_packed=false;
    std::string source_status;
    bool source_failed=false;
    void set_source_status(std::string status,bool failed=false) {
        if(status!=source_status || failed!=source_failed) window.chromeDirty=true;
        source_status=std::move(status);
        source_failed=failed;
    }
    std::string last_render_backend;
    std::uint64_t latest_original_frames=0,latest_worker_frames=0,latest_ready_hits=0;
    void trace_scope(int next) {
        if(scope_status==next) return;
        scope_status=next;
        const char* detail=next==0?"Workspace or docker hidden":next==1?"Viewer closed":
             next==2?"No current project snapshot":next==3?"Invalid or oversized canvas":
             next==4?"Current editor selected":"Pinned Viewer selected";
        clog::emit(clog::Level::trace,"viewer",next<=3?"presentation skipped":"presentation target",detail);
    }

    Window window;
    meter::Meter playback;
    meter::Reading reading;
    perf::Nanoseconds meterDraw=0;
    void refresh_meter(perf::Nanoseconds now) {
        const auto next=playback.read(now);
        // Limit chrome invalidations during clocked playback. A new drop
        // turns red on the next UI poll, even in the middle of an interval.
        if(next!=reading && (next.stopped!=reading.stopped || next.warning!=reading.warning ||
            perf::elapsed(meterDraw,now)>=200'000'000)) {
            reading=next;meterDraw=now;window.chromeDirty=true;
        }
    }
    void clear_meter() {
        playback={};reading={};meterDraw=0;window.chromeDirty=true;
    }
    Settings settings;
    DisplayChips chips;
    std::string projectPath,projectDisplay,projectView;
    requests::Admission admission;
    bool coverage_enabled=history_enabled() || ram_history_enabled();
    CoverageContext coverage_context;
    std::shared_ptr<native_coverage::Mailbox> coverage=std::make_shared<native_coverage::Mailbox>();
    std::optional<std::pair<double,double>> selection;
    void* selection_project=nullptr;
    perf::Clock::time_point selection_begin{};
    std::optional<Snapshot> selection_source;
    std::shared_ptr<PreviewJob> preview;
    ram::Report report;
    std::string preview_status,preview_error,tab_label;
    std::uint64_t observed=0,missed_paints=0;
    bool reported=false;
    bool use_display=false,preview_cpu=false;
    void stop_preview() {
        if(preview)playback.begin(meter::Mode::stopped,perf::ns(),0);
        preview.reset();observed=missed_paints=0;reported=false;preview_status.clear();window.chromeDirty=true;
    }
    std::shared_ptr<Transport> transport;
    TransportLog presentations;
    std::shared_ptr<Scrub> scrub;
    std::weak_ptr<Scrub> scrub_fallback;
    double scalar=0,second=0;
    bool continuous=false;
    std::shared_ptr<Scrub> pointer;
    std::weak_ptr<const host::PreparedProject> guideSnapshot;
    Time guideTime{};
    bool guidePlaying=false;
    bool pendingInput=false;
    perf::Nanoseconds zoomTick=0;
    bool clock_failed=false;
    // Count the entire transport, including time beyond the bounded CSV.
    struct Cadence {
        std::uint64_t generation=0,previous=0,skipped=0,starts=0,repeats=0;
        std::int64_t frame=-1;
        void add(const perf::Row& r) {
            if(generation!=r.generation) {
                generation=r.generation;previous=0;++starts;
            }
            if(r.sequence>previous)skipped+=r.sequence-previous-1;
            if(frame==r.frame)++repeats;
            previous=r.sequence;frame=r.frame;
        }
    } cadence;
    std::optional<double> stalled;
    void collect() {
        TransportLog::Record record;
        while(presentations.pop(record)) {
            auto& row=record.row;
            const bool current=(row.playing?bool(transport):bool(scrub)) && row.generation==admission.epoch();
            row.result_observed=true;row.at=perf::ns();
            row.event=current?perf::Event::accepted:perf::Event::stale;
            if(row.ticket.id)trace.append(row);
            if(!current)continue;
            if(!row.playing) {
                // A transient preview never counts as a transport frame or
                // as a hit in the persistent display history.
                lastAccepted=wanted.id;shown=requested;stamp=desiredTime;
                image.reset();gpu=true;last_packed=record.packed;last_ram_replay=false;
                continue;
            }
            if(record.hit) {
                ++idle_hits;++play_hits;
                idle_decodes+=row.decodes;idle_composes+=row.composes;
            } else ++play_misses;
            cadence.add(row);
            playback.present(row.present_end,row.direct_api_ok,row.generation,row.sequence,row.frame);
            latest_original_frames=record.original;
            latest_worker_frames=record.workers;
            latest_ready_hits=record.ready;
            lastAccepted=wanted.id;shown=requested;
            stamp=frame_time(row.frame,shown->scene.frame_rate);
            gpu=true;last_packed=record.packed;last_ram_replay=record.ram;
        }
    }
    // Declared after admission and window so the renderer is stopped before
    // either disappears, including plugin unload. Engine lives on this worker.
    requests::Worker<Work,WorkerReply> worker{[engine=Engine{history_enabled(),ram_history_enabled(),coverage},
                                        &gate=admission,&log=presentations,&progress=pipelines](Work w) mutable -> WorkerReply {
        progress.rendering.store(w.stamp.id,std::memory_order_release);
        w.options.pipeline_activity=progress.activity;
        if(w.continuous)return run_scrub(engine,w,gate,&log);
        if(w.transport)return run_transport(engine,w,gate,log);
        if(w.job)return preview_work(engine,w,gate);
        auto done=render_work(engine,std::move(w),gate);
        // During playback consume the single lease immediately, outside the
        // renderer lock. present_work rechecks the epoch after the GPU copy.
        // Stopped requests still require UI confirmation of the exact caret.
        if(requests::fast_present(done.stamp,bool(done.result.completed)))
            return present_work(std::move(done),gate);
        return done;
    },[&gate=admission](requests::ClockEnd old,const Work& next) noexcept {
        return requests::retire_clock_end(old,next.stamp,next.transport && !next.continuous,gate.epoch(),perf::ns());
    }};
    requests::Worker<Done,Done> presenter{[&gate=admission](Done w) {
        return present_work(std::move(w),gate);
    }};
    std::optional<Done> awaiting_present;
    std::optional<Work> fallback;
    bool presenting=false;
    requests::Stamp wanted;
    perf::Row desiredTrace;
    Snapshot requested;
    Time desiredTime{};
    requests::Count requestId=0,lastAccepted=0,submittedId=0;
    std::optional<RendererOptions> desiredOptions;
    std::optional<double> playhead;
    perf::Nanoseconds playTick=0;
    int syncMs=0;
    bool closing=false,reopen=false,reopenFlip=false;
    void forget() {
        pipelines.interrupt();
        if(pipelines.update(0,0))window.chromeDirty=true;
        idle.interrupt();
        admission.invalidate();transport.reset();scrub.reset();continuous=false;
        if(preview)stop_preview();
        wanted={};requested.reset();playhead.reset();playTick=0;
        awaiting_present.reset();fallback.reset();
    }
    std::shared_ptr<Image> image,b;
    void* owner=nullptr;
    void* source=nullptr;
    std::string composition;
    Snapshot shown;
    RenderBackend currentBackend=RenderBackend::automatic;
    Time stamp{};
    bool flip=false;
    bool dirty=true,freeze=false,gpu=false,locked=false;
    int oldX=0,oldY=0,buttons=0;
    std::pair<int,int> roiPress{};
    std::string error,guideRequest,sampleStatus,pickToken,pickStatus;
    Guide guide;
    bool dragging=false;
    int dragIndex=-1;
    void input(int iw,int ih,bool picking){
        auto& s=settings;auto& w=window;
        if(w.adjustment.key && w.keys.find(char(27))!=std::string::npos) {
            w.adjustment.cancel();
            w.keys.erase(w.keys.find(char(27)),1);
        }
        if(w.adjustment.update(s.exposure,s.gamma)) {displayEdit=0;dirty=true;}
        for(char key:w.keys){
            switch(std::tolower(static_cast<unsigned char>(key))){
            case 'p':continue; // Sampling is handled before navigation.
            case 'f':s.zoom=1;s.panX=s.panY=s.overscan=0;break;
            case '1':s.overscan=0;s.zoom=std::max(double(iw)/w.w,double(ih)/w.h);break;
            case '+':case '=':s.zoom=drag::wheel(s.zoom,true);continue;
            case '-':s.zoom=drag::wheel(s.zoom,false);continue;
            case 't':s.checker=!s.checker;break;
            case 'q':s.resolution=(s.resolution+1)%chrome::resolutionCount;break;
            case '5':case '6':case '7':case '8':case '9':s.resolution=key-'5';break;
            case 's':s.overscan=s.overscan?0:.15;break;
            case 'a':s.mode=0;break;
            case 'b':if(b)s.mode=1;else freeze=true;break;
            case 'v':freeze=true;break;
            case 'x':b.reset();freeze=false;s.mode=0;break;
            case 'w':case 'd':if(b)s.mode=key=='w'||key=='W'?2:3;else freeze=true;break;
            case 'c':s.channel=(s.channel+1)%5;break;
            case 'i':s.inspect=!s.inspect;break;
            case 'r':s.roi=!s.roi;s.x0=s.y0=0;s.x1=iw;s.y1=ih;break;
            case 'l':lock();break;
            case 'u':displayEdit=0;s.raw=!s.raw;break;
            case 'e':case 'g':case 'o':edit(s,char(std::tolower(static_cast<unsigned char>(key))));break;
            case 27:if(dragging) dragging=false;else w.close=true;break;
            }
            dirty=true;
        }
        w.keys.clear();
        if(!picking && ((w.buttons&2) || w.panRelease)) {
            const auto origin=w.panPress.value_or(std::make_pair(oldX,oldY));
            const auto xy=w.panRelease.value_or(std::make_pair(w.mx,w.my));
            if(w.panPress || (buttons&2)) {
                s.panX+=double(xy.first)-origin.first;s.panY+=double(xy.second)-origin.second;
            }
        } else if(!picking && !dragging && ((w.buttons&1) || w.leftRelease)) {
            const auto xy=w.leftRelease.value_or(std::make_pair(w.mx,w.my));
            if(s.roi) {
                drag::Motion roi;
                roi.kind=drag::Kind::roi;roi.start=roiPress;
                roi.view={w.w,w.h,iw,ih,s.zoom,s.panX,s.panY,s.overscan};
                roi.at(xy.first,xy.second).apply(s);
            } else if(s.mode==2)s.wipe=std::clamp(double(xy.first)/w.w,0.,1.);
        }
        buttons=w.buttons;oldX=w.mx;oldY=w.my;
    }
    bool paint(const std::vector<unsigned>& pixels={}){
        auto& s=settings;auto& w=window;
        chrome::State ui;
        ui.playback=reading;
        ui.checker=s.checker;ui.resolution=s.resolution;
        ui.mode=s.mode;ui.channel=s.channel;ui.stored=bool(b);
        ui.roi=s.roi;ui.inspect=s.inspect;ui.overscan=s.overscan!=0;
        ui.locked=locked;ui.raw=s.raw;ui.ocio=!s.path.empty();
        std::ostringstream status,meta,ev,gamma;
        ev<<std::setprecision(3)<<s.exposure;gamma<<std::setprecision(3)<<s.gamma;
        ui.exposure=ev.str();ui.gamma=gamma.str();
        if(!error.empty()){status<<error;ui.issue=true;}
        else if(!preview_status.empty()){status<<preview_status;ui.pin_status=true;}
        else if(!preview_error.empty()){status<<preview_error;ui.issue=true;}
        else if(!pickToken.empty()){
            status<<(pickStatus.empty()?"Pick RGB: click the current image   Esc: cancel":pickStatus.c_str());
            ui.issue=true; // The pending action instruction takes precedence over hover help.
        }
        else if(pipelines.phase>=0 && !source_failed) {
            status<<pipelines.message;ui.pin_status=true;ui.spinner=pipelines.phase;
        }
        else if(!source_status.empty() && source_status!="Original: Ready") {
            status<<source_status; ui.pin_status=true; ui.issue=source_failed;
        }
        else if(s.inspect && image && inside(0,w.w,w.mx) && inside(0,w.h,w.my)){
            View view{w.w,w.h,image->w,image->h,s.zoom,s.panX,s.panY,s.overscan};
            auto [x,y]=view.source(w.mx,w.my);
            status<<(sampleStatus.empty()?"P: sample RGB":sampleStatus.c_str())<<"   ";
            status<<x<<", "<<y<<"  "<<spaces[image->space]<<" premult  A";
            for(float c:image->at(x,y))status<<" "<<std::setprecision(9)<<c;
            if(b){status<<"   B";for(float c:b->at(x,y))status<<" "<<c;}
        }else if(!source_status.empty()) status<<source_status;
        else if(s.raw)status<<"Raw display";
        else if(!s.path.empty())status<<s.display<<" / "<<s.view<<(s.look.empty()?"":" / "+s.look);
        else status<<"sRGB display";
        if(!tab_label.empty()) meta<<tab_label<<"   |   ";
        if(!s.resolution && !ui.pin_status)meta<<chrome::resolutions[s.step]<<"   |   ";
        if(!ui.pin_status) meta<<int(s.zoom*100)<<"%   |   "<<(gpu?"Vulkan":"FP32");
        ui.status=status.str();ui.meta=meta.str();
        return w.paint(pixels,tab_label.empty()?"ReaMier Viewer":"ReaMier Viewer - "+tab_label,ui);
    }
};
std::unique_ptr<Session> session;
appearance::Palette theme=appearance::dark;
int profileScale=100;
}
bool active(){return bool(session);}
std::uint64_t begin_display_edit(){
    static std::uint64_t serial=0;
    return session?(session->displayEdit=++serial):0;
}
bool apply_display(std::uint64_t token,char field,const Settings& draft){
    if(!token || !session || session->displayEdit!=token || session->closing || session->window.close)return false;
    auto& current=session->settings;
    if(field=='e')current.exposure=draft.exposure;
    else if(field=='g')current.gamma=draft.gamma;
    else if(field=='o'){
        current.path=draft.path;current.display=draft.display;
        current.view=draft.view;current.look=draft.look;
        current.raw=false;++current.colorRevision;
    }else return false;
    session->displayEdit=0;
    session->dirty=true;
    return true;
}
void set_tab_label(const std::string& label) {
    if(session && session->tab_label!=label) {
        session->tab_label=label;
        session->window.chromeDirty=true;
    }
}
std::string ram_preview_status() {
    return session?session->preview_status:std::string{};
}
std::string idle_preview_status() {
    if(!session || session->closing || session->window.close)return "Viewer closed";
    const auto& v=*session;
    const auto& idle=v.idle;
    if(idle.paused)return idle.paused;
    if(!idle.active)return "Waiting for a preview range";
    const auto report=idle.latest(v.idle_report,v.coverage_context.epoch);
    const auto frames=report?report->frames:0;
    std::string text=idle.reason?idle.reason:frames?"Caching":"Waiting for first frame";
    if(frames)text+=" ("+std::to_string(frames)+(frames==1?" frame)":" frames)");
    return text;
}
bool toggle_ram_preview(double left,double right,void* project,Snapshot source) {
    if(!session || session->closing || session->window.close)return false;
    auto& v=*session;
    const bool stop=v.preview || v.selection;
    v.forget();v.stop_preview();v.selection.reset();v.selection_source.reset();v.preview_error.clear();v.dirty=true;
    if(stop)return true;
    if(!(left>=0 && left<right && std::isfinite(right)))return false;
    v.selection_begin=perf::Clock::now();
    v.selection={{left,right}};v.selection_project=project;
    if(source)v.selection_source=std::move(source);
    v.preview_cpu=false;
    v.preview_status="RAM preview queued";
    return true;
}
void set_theme(const appearance::Palette& new_theme){
    if(theme==new_theme)return;
    theme=new_theme;
    if(session){
        session->window.theme=theme;
        // A palette change is a chrome repaint, not a new Viewer frame.
        session->window.chromeDirty=true;
    }
}

void set_ui_scale(int percent){
    profileScale=appearance::ui_choice(profileScale,percent);
    if(session)session->window.userPercent=profileScale;
}

std::string hdr_color_chips(void* project,const std::array<double,6>& working) {
    if(!session || !project || !session->owner || session->source!=project || session->locked ||
       session->window.close || session->window.w<=0 || session->window.h<=0) return "viewer";
#ifdef REAMIER_DOCK
    if(session->window.placement<=0) return "viewer";
#endif
    const auto& v=*session;
    const auto& s=v.settings;
    const auto& p=v.chips;
    if(s.channel || s.mode || s.roi || s.overlayMode) return "rgb";
    if(!v.error.empty()) return "error";
    const auto& a=p.settings;
    const bool fresh=!v.dirty && v.error.empty() && v.lastAccepted==v.wanted.id && v.shown && s.path==a.path && s.display==a.display &&
        s.view==a.view && s.look==a.look && s.raw==a.raw && s.exposure==a.exposure && s.gamma==a.gamma &&
        s.colorRevision==a.colorRevision;
    if(!allow_hdr_chip(v.source==project,fresh,!s.channel,p.workingSpace>=1 && p.workingSpace<=4 &&
        bool(p.processor))) return "pending";
    // A direct GPU surface is not the OCIO CPU path. Provide the default sRGB
    // conversion as a labeled reference rather than claiming display parity.
    try {
        std::ostringstream result;
        result.imbue(std::locale::classic());
        result<<(p.direct ? "reference" : s.raw ? "raw" : p.processor->ocio ? "ocio" : "default")<<" "<<
            (p.workingSpace==4 ? "ACEScg" : "Linear-Rec.709")<<" ";
        for(int j=0;j<6;j+=3) {
            Pixel rgba{0,0,0,1};
            for(int i=0;i<3;++i) {
                if(!std::isfinite(working[j+i]) || std::abs(working[j+i])>1e30) return "error";
                rgba[i]=float(working[j+i]);
            }
            reamier::convert_rgb(rgba.data(),scene_linear_space(p.workingSpace),p.workingSpace);
            result<<std::hex<<std::setw(6)<<std::setfill('0')<<
                p.processor->color(rgba,p.workingSpace,s,false,true)<<" ";
        }
        result<<std::dec<<std::setprecision(5)<<s.exposure<<" "<<s.gamma<<"\n";
        auto clean=[](const std::string& x) {
            auto copy=x;
            for(char& c:copy) if(static_cast<unsigned char>(c)<32 || c==127) c=' ';
            return copy;
        };
        if(!s.raw && p.processor->ocio) {
            result<<clean(s.display)<<" / "<<clean(s.view);
            if(!s.look.empty()) result<<" / "<<clean(s.look);
        } else result<<(s.raw ? "Raw" : "sRGB");
        return result.str();
    }catch(const std::exception&) { return "error"; }
}
void interrupt_idle(){
    if(!session)return;
    session->idle.paused="REAPER busy";
    if(session->transport || session->scrub)session->forget();
    else {session->idle.interrupt();session->pipelines.interrupt();}
}
void shutdown(){interrupt_idle();if(session) session->admission.invalidate();session.reset();}
void toggle(){
    if(session){session->forget();session->window.close=true;return;}
    auto v=std::make_unique<Session>();
    v->window.theme=theme;
    v->window.userPercent=profileScale;
    v->window.open();
    session=std::move(v);
}
void show(bool flip){
    if(!session)toggle();
    if(session->closing){session->reopen=true;session->reopenFlip=flip;return;}
    session->forget();session->selection.reset();session->selection_source.reset();session->stop_preview();
    session->window.close=false;
    session->flip=flip;
    session->dirty=true;
}
void tick(void* root,void* project,Snapshot snap,double seconds,RendererOptions options,bool locked,bool hidden,std::string request,std::string* response,bool playing,std::string overlay,std::string pick,IdleInput background){
    const auto ticket=trace.tick();
    perf::Row point;point.ticket=ticket;point.playing=playing;
    const auto event=[&](perf::Event kind) noexcept {
        if(!ticket.id) return;
        point.event=kind;point.at=perf::ns();trace.append(point);
    };
    if(!session){event(perf::Event::viewer_closed);return;}
    auto& v=*session;auto& w=v.window;
    v.idle.paused="Waiting for visible Viewer and project";
    v.collect();
    w.poll();
    const bool live=playing && background.liveInput && background.speed>0 && !locked;
    const bool canDrag=live || (!playing && !background.busy);
    // A static guide is presentation-only. Never admit Transform gestures
    // during playback or in a manual preview loop.
    const bool transformWire=request.find(" @transform ")!=std::string::npos;
    const bool automaticGuide=transformWire || request.rfind("auto:",0)==0;
    if(!drag::gizmo_visible(automaticGuide,playing,v.selection || v.preview))request.clear();
    const bool interaction=w.buttons || w.leftPress || !w.keys.empty() || v.dragging ||
        (playing && !request.empty()) || !pick.empty() || !overlay.empty();
    if(playing || interaction || background.busy || hidden || w.close || !snap || !root) {
        v.idle.interrupt();
        v.pipelines.interrupt();
    }
    if(v.syncMs!=background.syncMs) {
        // A 1 ms edit is intentional even when it rounds to the same frame.
        // Revoke queued GPU work before issuing the newly timed request.
        v.forget();
        v.stalled.reset();
        v.syncMs=background.syncMs;
    }
    if(!playing)v.clock_failed=false;
    if(!playing || v.stalled!=seconds)v.stalled.reset();
    if(v.transport && (!playing || (interaction && !live) || background.speed<=0))v.forget();
    if(!playing && (v.play_hits || v.play_misses)) {
        clog::emit(clog::Level::info,"viewer","Ordinary playback cache",
            "idle_hits="+std::to_string(v.play_hits)+" other="+std::to_string(v.play_misses)+
            " hit_decodes="+std::to_string(v.idle_decodes)+" hit_composes="+std::to_string(v.idle_composes)+
            " clock_starts="+std::to_string(v.cadence.starts)+" skipped="+std::to_string(v.cadence.skipped)+
            " repeats="+std::to_string(v.cadence.repeats));
        v.cadence={};
        v.play_hits=v.play_misses=v.idle_decodes=v.idle_composes=0;
    }
    if((v.preview || v.selection) && w.keys.find(char(27))!=std::string::npos) {
        w.keys.erase(w.keys.find(char(27)),1);
        toggle_ram_preview(0,0);
    }
    // Expose/WM_PAINT also sets dirty. Only a changed presentation target
    // invalidates a live job; the next loop frame covers an ordinary expose.
    const auto absorb_expose=[&] {
        const auto& ctx=v.coverage_context;
        if(w.dirty && (v.preview || v.transport) && ctx.epoch && w.canvas==ctx.canvas && w.platform==ctx.platform &&
           w.w==ctx.w && w.h==ctx.h) {
            w.dirty=false;w.chromeDirty=true;
        }
    };
    absorb_expose();
    if(playing || hidden || w.close || !root || !snap || locked ||
       (v.selection_source && *v.selection_source!=snap) ||
       (v.selection && v.selection_project && v.selection_project!=project)) {
        v.selection.reset();v.selection_source.reset();
        if(v.preview || !v.preview_status.empty()){v.forget();v.stop_preview();}
        v.use_display=false;v.preview_cpu=false;
    }
    if(v.wanted.id && (hidden || w.close || w.dirty || !root || !snap ||
       v.owner!=root || v.source!=project || v.locked!=locked || v.requested!=snap ||
       v.wanted.playing!=playing || !v.desiredOptions || !same_options(options,*v.desiredOptions))) v.forget();
    point.viewer_w=w.w;point.viewer_h=w.h;
    if(snap){point.width=snap->scene.width;point.height=snap->scene.height;}
    auto pressed=std::exchange(w.leftPress,std::nullopt);
#ifdef REAMIER_DOCK
    if(!w.close){
        bool visible=w.arrange(hidden,true,v.flip);
        v.flip=false;
        if(!visible){v.idle.discard();v.coverage_context.reset();event(perf::Event::hidden);v.trace_scope(0);if(v.wanted.id)v.forget();v.clear_meter();v.dirty=true;return;}
        absorb_expose();
        if(w.dirty && v.wanted.id)v.forget();
    }
#else
    if(hidden) w.close=true;
#endif
    // A button release from the old viewport must never commit a guide edit
    // or make a pending picker sample a different pixel after a DPI change.
    if(std::exchange(w.scaleChanged,false)){
        v.dragging=false;v.dragIndex=-1;v.buttons=0;
        pressed.reset();
    }
    if(w.close){
        v.coverage_context.reset();
        event(perf::Event::closing);
        v.trace_scope(1);
        if(!v.closing){v.forget();v.closing=true;}
        if(auto reply=v.worker.try_take()) {
            if(auto* discarded=std::get_if<Done>(&*reply);discarded && discarded->trace.ticket.id) {
                discarded->trace.event=perf::Event::discarded_on_close;
                discarded->trace.at=perf::ns();trace.append(discarded->trace);
            }
        }
        v.idle.worker.try_close();
        v.presenter.try_close();
        if(v.presenter.exited())v.worker.try_close(); // retire WSI before its renderer owner
        if(v.worker.exited() && v.idle.worker.exited()){
            const bool reopen=v.reopen,flip=v.reopenFlip;
            shutdown();
            if(reopen) show(flip);
        }
        return;
    }
    if(!root || !snap){
        v.idle.discard();v.coverage_context.reset();
        event(perf::Event::no_snapshot);
        v.trace_scope(2);
        v.set_source_status({});
        if(v.owner){v.owner=nullptr;v.b.reset();v.image.reset();v.shown.reset();v.clear_meter();}
        if(w.chromeDirty)v.paint();
        return;
    }
    if(w.w<=0 || w.h<=0 || size_t(w.w)*w.h>33554432 || !std::isfinite(seconds)){
        v.idle.discard();v.coverage_context.reset();
        if(v.wanted.id)v.forget();
        event(perf::Event::invalid);v.trace_scope(3);return;
    }
    if(v.idle.enabled && background.end>0 && !v.preview && !v.selection && v.use_display) {
        v.use_display=false;v.preview_cpu=false;
    }
    if(v.use_display && !v.selection &&
       (v.source!=project || v.owner!=root || v.coverage_context.snapshot.lock()!=snap ||
        v.coverage_context.revision!=snap->revision || !v.desiredOptions || !same_options(*v.desiredOptions,options))) {
        v.use_display=false;v.preview_cpu=false;v.dirty=true;
    }
    const auto rate=snap->scene.frame_rate;
    const auto loop=ram::selection(background.loop_start,background.loop_end,rate);
    // Pinned composition times have already been mapped out of the
    // editor's coordinate system and cannot use its loop indices.
    const bool insideLoop=playing && !locked && seconds>=background.loop_start && seconds<background.loop_end;
    const auto frame=transport_policy::playback_frame(insideLoop,std::llround(seconds*rate.to_double()),
                                                      loop.first,loop.first+ram::Index(loop.count));
    const auto time=frame_time(frame,rate);
    const auto now=perf::ns();
    if(v.wanted.id && !playing && v.desiredTime!=time) v.forget();
    if(playing && !v.transport && v.playhead) {
        // REAPER provides clock position rather than a seek serial. Treat a
        // transport discontinuity larger than clock + frame jitter as new.
        const auto wall=double(perf::elapsed(v.playTick,now))/1e9;
        if(std::abs(seconds-*v.playhead)>std::max(.25,4*wall+2/rate.to_double())) v.forget();
    }
    v.trace_scope(locked?5:4);
    if(v.owner!=root || v.source!=project || v.composition!=snap->scene.bake_owner)v.clear_meter();
    if(v.owner!=root){
        v.presented=-1;v.have_decode=false;v.have_gpu_decode=false;v.have_original_decode=false;v.have_playback_buffer=false;v.last_render_backend.clear();
        v.owner=root;v.b.reset();v.image.reset();v.freeze=false;v.settings={};
        v.projectPath.clear();v.projectDisplay.clear();v.projectView.clear();
        v.dirty=true;
    }
    if(v.projectPath!=snap->scene.ocio_config || v.projectDisplay!=snap->scene.ocio_display ||
       v.projectView!=snap->scene.ocio_view) {
        v.displayEdit=0;
        v.projectPath=v.settings.path=snap->scene.ocio_config;
        v.projectDisplay=v.settings.display=snap->scene.ocio_display;
        v.projectView=v.settings.view=snap->scene.ocio_view;
        v.settings.look.clear();v.settings.raw=false;++v.settings.colorRevision;
        v.dirty=true;
    }
    const bool changedSource=v.source!=project || v.composition!=snap->scene.bake_owner;
    if(changedSource){v.displayEdit=0;w.adjustment={};}
    if(changedSource || options.backend!=v.currentBackend) {
        v.have_decode=false;
        v.have_gpu_decode=false;
        v.have_original_decode=false;v.have_playback_buffer=false;
    }
    if(changedSource || w.dirty || v.locked!=locked || options.backend!=v.currentBackend ||
       !v.desiredOptions || !same_options(options,*v.desiredOptions)){
        if(changedSource) {
            v.composition=snap->scene.bake_owner;
            v.image.reset();v.b.reset();v.shown.reset();v.freeze=false;v.chips={};v.error.clear();
            v.dragging=false;v.dragIndex=-1;v.guideRequest.clear();v.sampleStatus.clear();pressed.reset();
            v.settings.mode=0;
        }
        v.currentBackend=options.backend;
        v.desiredOptions=options;
        v.source=project;v.locked=locked;w.dirty=false;v.dirty=true;
    }
    if(v.requested!=snap || v.wanted.playing!=playing) v.dirty=true;
    if(v.pickToken!=pick) {
        v.pickToken=std::move(pick);
        v.pickStatus.clear();
        v.dirty=true;
        pressed.reset(); // Never consume a click queued before arming a new token.
    }
    const bool picking=!v.pickToken.empty();
    bool moved=w.mx!=v.oldX || w.my!=v.oldY;
    if(moved) v.sampleStatus.clear();
    const bool current=!playing && !v.dirty && v.lastAccepted==v.wanted.id && v.error.empty() &&
        v.shown==snap && v.image && v.stamp==time;
    if(picking) {
        const auto& s=v.settings;
        if(w.keys.find(char(27))!=std::string::npos) {
            w.keys.erase(std::remove(w.keys.begin(),w.keys.end(),char(27)),w.keys.end());
            if(response) *response="@pick cancel";
        } else if(pressed) {
            // Only a native button-down event inside the Viewer canvas can
            // sample. No screen/clipboard paths or queued delayed click.
            auto [x,y]=*pressed;
            const bool canvas=inside(0,w.w,x) && inside(0,w.h,y);
            const bool single=!locked && !s.roi && !s.mode && !s.overlayMode && overlay.empty() && w.keys.empty();
            std::optional<std::array<float,3>> rgb;
            if(current && canvas && single) {
                View image{w.w,w.h,v.image->w,v.image->h,s.zoom,s.panX,s.panY,s.overscan};
                auto uv=image.source(x,y);
                rgb=sample_rgb(v.image->at(uv.first,uv.second));
            }
            if(response && allow_color_pick(picking,current,single,canvas,bool(rgb))) {
                std::ostringstream color;
                color.imbue(std::locale::classic());
                color<<"@pick "<<spaces[v.image->space]<<std::setprecision(9);
                for(auto value:*rgb) color<<" "<<value;
                *response=color.str();
            } else {
                v.pickStatus=!single ? "Pick RGB: use Viewer A without ROI or an overlay   Esc: cancel" :
                    !current ? "Pick RGB: wait for the current frame and click again   Esc: cancel" :
                    "Pick RGB: click a non-transparent pixel inside the image   Esc: cancel";
                v.paint();
            }
        }
    }
    if(!picking && (w.keys=="p" || w.keys=="P")) {
        const auto& s=v.settings;
        std::optional<std::array<float,3>> rgb;
        if(current) {
            View view{w.w,w.h,v.image->w,v.image->h,s.zoom,s.panX,s.panY,s.overscan};
            auto [x,y]=view.source(w.mx,w.my);
            rgb=sample_rgb(v.image->at(x,y));
        }
        if(response && !v.dragging) {
            *response="@rgb ";
            v.sampleStatus="Sample unavailable";
            if(allow_sample(s.inspect,current,!locked && !s.roi && !s.mode,bool(rgb))) {
                std::ostringstream color;
                color.imbue(std::locale::classic());
                color<<spaces[v.image->space]<<std::setprecision(9);
                for(auto value:*rgb) color<<" "<<value;
                *response+=color.str();
                v.sampleStatus="RGB sampled";
            }
        }
        moved=true;
    }
    auto& settingsRef=v.settings;
    std::string stage;
    int mode=0;
    std::istringstream overlayRequest(overlay);
    if(locked || !(overlayRequest>>mode>>stage) || mode<1 || mode>6) {
        mode=0;
        stage.clear();
    }
    if(settingsRef.overlayId!=stage || settingsRef.overlayMode!=mode) {
        settingsRef.overlayId=stage;
        settingsRef.overlayMode=mode;
        v.dirty=true;
    }
    const bool armed=live && !background.guideBinding.empty();
    const bool blocked=picking || settingsRef.roi || settingsRef.mode!=0;
    if(!scrub_policy::allow_guide(!request.empty(),locked,playing,armed,blocked))request.clear();
    const bool guideChanged=v.guideRequest!=request;
    const bool validDrag=scrub_policy::valid_preview(v.dragging,v.guidePlaying,playing,
        !guideChanged && v.guideSnapshot.lock()==snap && (live || v.guideTime==time));
    if(guideChanged || (v.dragging && !validDrag)) {
        v.guideRequest=request;
        v.dragging=false;
        v.pointer.reset();
        v.dirty=true;
    }
    std::string token,stageId;
    double gx=0,gy=0;
    std::istringstream message(request);
    message.imbue(std::locale::classic());
    std::vector<std::pair<double,double>> coords;
    message>>token>>stageId;
    std::optional<TransformTarget> transform;
    bool move=false,size=false,turn=false;
    if(transformWire) {
        std::string marker;
        if(message>>marker>>move>>size>>turn && marker=="@transform" &&
           (message>>std::ws).eof() && !snap->pending && snap->error.empty()) {
            try {transform=transformTarget(*snap,time,stageId);}
            catch(const std::invalid_argument&) {}
        }
    } else while(message>>std::ws && !message.eof()) {
        if(!(message>>gx>>gy) || !(std::abs(gx)<=17 && std::abs(gy)<=17) || coords.size()>=64) {
            coords.clear();
            break;
        }
        coords.emplace_back(gx,gy);
    }
    View view{w.w,w.h,snap->scene.width,snap->scene.height,settingsRef.zoom,settingsRef.panX,settingsRef.panY,settingsRef.overscan};
    Affine toLocal=identity_affine,toCanvas=identity_affine;
    if(!coords.empty()) {
        try {
            auto matrix=guideMatrix(*snap,time,stageId);
            if(!matrix) coords.clear();
            else { toLocal=*matrix; toCanvas=inverse(toLocal); }
        } catch(const std::invalid_argument&) { coords.clear(); }
    }
    const auto bindings=coords.size()<=4 && !coords.empty()?
        drag::bindings(background.guideBinding,token,coords.size()):std::vector<drag::Fields>{};
    auto projectHandles=[&] {
        if(transform)return transform->frame.project(view);
        Guide result;
        if(!bindings.empty() && bindings[0][0].key.rfind("vertex_",0)!=0) {
            if(bindings.size()==1 && bindings[0][0].key!="translate_x")result.shape=Guide::Shape::target;
            if(bindings.size()==2)result.shape=Guide::Shape::segment;
            if(bindings.size()==4) {
                constexpr const char* keys[]={"top_left_x","top_right_x","bottom_right_x","bottom_left_x"};
                unsigned corners=0;
                for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)
                    if(bindings[i][0].key==keys[j]){result.order[j]=i;corners|=1u<<j;}
                if(corners==15)result.shape=Guide::Shape::quad;
            }
        }
        for(auto [x,y]:coords) {
            auto uv=map_handle(toCanvas,x,y,view.iw,view.ih);
            result.points.push_back(view.screen(uv.first,uv.second));
        }
        return result;
    };
    // Hit-test the press, even if several pointer messages preceded this tick.
    if(!picking && pressed)v.roiPress=*pressed;
    // The press and release may have queued against the previous effect.
    if(!picking && drag::gizmo_press(bool(pressed),!guideChanged,!request.empty())) {
        v.dragIndex=projectHandles().hit(pressed->first,pressed->second);
        v.dragging=v.dragIndex>=0 && (!transform || (canDrag &&
            drag::gizmo_slot(v.dragIndex,move,size,turn)));
        if(v.dragging){v.guideSnapshot=snap;v.guideTime=time;v.guidePlaying=playing;}
    }
    const auto viewportState=[&] {
        const auto& s=settingsRef;
        return std::make_tuple(s.panX,s.panY,s.zoom,s.wipe,s.x0,s.y0,s.x1,s.y1);
    };
    const auto before=viewportState();
    const bool wheel=w.keys.find_first_of("+-=")!=std::string::npos;
    if(w.buttons || !canDrag || locked || picking)v.zoomTick=0;
    else if(wheel)v.zoomTick=now;
    else if(!w.keys.empty() || v.dirty || !v.wanted.id || !v.pointer || !v.pointer->fresh())v.zoomTick=0;
    const bool newPress=w.panPress || pressed;
    const auto released=w.leftRelease;
    v.input(snap->scene.width,snap->scene.height,picking);
    w.leftRelease.reset();w.panPress.reset();w.panRelease.reset();
    view={w.w,w.h,snap->scene.width,snap->scene.height,settingsRef.zoom,settingsRef.panX,settingsRef.panY,settingsRef.overscan};
    if(settingsRef.roi || settingsRef.mode!=0){coords.clear();transform.reset();}
    Guide next=projectHandles();
    if(!guide_slot(next.points.size(),v.dragIndex) || (transform && (!canDrag ||
       !drag::gizmo_slot(v.dragIndex,move,size,turn) || before!=viewportState())))v.dragging=false;
    if(v.dragging) {
        const auto xy=released.value_or(std::make_pair(w.mx,w.my));
        const bool held=(w.buttons&1) && !released;
        const auto action=scrub_policy::guide_action(validDrag || bool(pressed),held,
            inside(0,w.w,xy.first) && inside(0,w.h,xy.second),w.close);
        const auto commit=[&](std::pair<double,double> values) {
            if(!response)return;
            std::ostringstream out;
            out.imbue(std::locale::classic());
            out<<token<<" "<<std::setprecision(17)<<values.first<<" "<<values.second<<" "<<v.dragIndex+1;
            *response=out.str();
        };
        if(transform) {
            const auto& frame=transform->frame;
            const auto values=frame.edit(view,v.dragIndex,v.roiPress,xy);
            if(values && action==1)next=gizmo::Frame{*values,frame.canvas}.project(view);
            if(drag::gizmo_apply(action==2 && values.has_value(),!playing,xy!=v.roiPress,bool(released)))
                commit(drag::axes(*values,v.dragIndex));
        } else if(action==1)next.points[v.dragIndex]=xy;
        else if(action==2 && released && xy!=v.roiPress) {
            const auto canvasPoint=view.normalized(xy.first,xy.second);
            commit(map_handle(toLocal,canvasPoint.first,canvasPoint.second,view.iw,view.ih));
        }
        if(!held)v.dragging=false;
    }
    // While playing the worker projects the guide at the frame's own
    // time. Moving handles alone must not restart the audio clock.
    const bool movement=(live ? next.points.size()!=v.guide.points.size() : next.points!=v.guide.points) ||
                        next.shape!=v.guide.shape || next.order!=v.guide.order || before!=viewportState();
    v.guide=std::move(next);
    if(w.close){v.coverage_context.reset();v.forget();event(perf::Event::closing);return;}
    auto scrub=background.scrub;
    if(scrub && ((playing && !live) || locked || picking || !scrub->fresh() || v.preview || v.selection))
        scrub.reset();
    // Never start a gesture worker while recording, rendering, recovering
    // from an underrun or playing another project. The panel is validated
    // separately by the host, which also marks its own active preview busy.
    std::optional<drag::Kind> kind;
    if(!scrub && canDrag && !locked && !picking && !v.freeze &&
       !v.preview && !v.selection && !snap->pending && snap->error.empty()) {
        if(v.dragging && (transform || !background.guideBinding.empty()))kind=drag::Kind::point;
        else if(w.buttons&2)kind=drag::Kind::pan;
        else if((w.buttons&1) && settingsRef.roi)kind=drag::Kind::roi;
        else if(!w.buttons && scrub_policy::wheel_active(v.zoomTick!=0,perf::elapsed(v.zoomTick,now)))
            kind=drag::Kind::zoom;
    }
    if(!kind || newPress || v.dirty || (v.pointer &&
       (v.pointer->motion->kind!=kind || !v.pointer->fresh() ||
        (wheel && *kind!=drag::Kind::zoom))))v.pointer.reset();
    if(kind && !v.pointer) {
        auto input=std::make_shared<Scrub>();
        auto& m=*(input->motion=std::make_shared<drag::Motion>());
        m.kind=*kind;m.view=view;
        m.start=*kind==drag::Kind::roi?v.roiPress:std::make_pair(w.mx,w.my);
        if(transform)m.frame=transform->frame;
        if(*kind==drag::Kind::point && transform) {
            m.start=v.roiPress;
            m.bind_transform(v.dragIndex);
            input->effect=stageId;input->key=m.fields[0].key;
            input->type=transform->type;input->id=transform->id;
            if(transform->insert) {
                auto& inserted=input->insert.emplace();
                inserted.id=stageId;inserted.service="reamier.transform";
                inserted.parameters={{"translate_x",0},{"translate_y",0},{"scale_x",1},
                                     {"scale_y",1},{"rotation_degrees",0}};
            }
        } else if(*kind==drag::Kind::point) {
            auto fields=drag::binding(background.guideBinding,token,v.dragIndex,coords.size());
            if(fields) {
                m.fields=std::move(*fields);m.slot=v.dragIndex;m.local=toLocal;
                input->effect=stageId;input->key=m.fields[0].key;
            } else kind.reset();
        } else for(const auto& xy:coords)
            m.handles.push_back(map_handle(toCanvas,xy.first,xy.second,view.iw,view.ih));
#ifdef _WIN32
        POINT origin{};
        if(m.kind!=drag::Kind::zoom && GetCapture()==HWND(w.handle) &&
           ClientToScreen(HWND(w.canvas),&origin)) {
            m.captured=true;m.originX=origin.x;m.originY=origin.y;
        }
#endif
        if(kind)v.pointer=std::move(input);
    }
    w.gesture=v.pointer;
    double scalar=scrub?scrub->value.load():0.,second=0;
    if(v.pointer) {
        auto& m=*v.pointer->motion;
        m.move(w.mx,w.my);m.zoom=view.zoom;v.pointer->heartbeat=now;
        auto p=m.read();
        if(live && m.kind==drag::Kind::point)p=m.at(p.mx,p.my,&toLocal);
        if(p.valid){scrub=v.pointer;scalar=p.x;second=p.y;}
    }
    const bool continuous=scrub && scrub!=v.scrub_fallback.lock() &&
        scrub_policy::interactive(!playing,native_surface(snap,v.settings,options),
            !locked && !v.freeze && !v.last_surface_fallback && !snap->pending && snap->error.empty(),
            !scrub->motion,scrub->motion && !scrub->navigation(),scrub->navigation());
    const bool same=scrub && v.scrub==scrub && v.continuous==continuous;
    const bool clockedDrag=live && scrub && !v.clock_failed && v.gpu && !v.last_surface_fallback &&
                           native_surface(snap,v.settings,options);
    if(v.scrub!=scrub || v.continuous!=continuous || (movement && (!same || !scrub->motion)))
        v.dirty=true;
    // CPU/inspection fallback still needs confirmation by the host timer.
    // Let the current result reach the presenter before taking the latest
    // sample. Replacing the project, gesture or destination takes priority.
    const bool changed=same && !continuous && !clockedDrag && (movement || v.scalar!=scalar || v.second!=second || v.pendingInput);
    const bool inFlight=v.wanted.id && v.submittedId==v.wanted.id && v.lastAccepted!=v.wanted.id;
    v.pendingInput=!v.dirty && scrub_policy::defer_update(same,inFlight,changed);
    if(changed && !v.pendingInput)v.dirty=true;
    if(v.dirty){
        if(v.wanted.id || v.selection)v.preview_error.clear();
        v.forget();v.dirty=false;v.shown.reset();v.error.clear();
    }
    v.scrub=scrub;v.continuous=continuous;v.scalar=scalar;v.second=second;
    // Host time is sampled on the UI thread. Once a working Vulkan
    // surface is established, send clock updates instead of frame jobs.
    const Transport::Sample beat{background.sampled?background.sampled:now,seconds,ticket};
    const bool inRange=background.loop_end<=background.loop_start ||
        (loop.count && seconds>=background.loop_start && seconds<background.loop_end &&
         (background.loop_end-background.loop_start)*rate.to_double()>double(loop.count)-.75);
    const bool supported=v.gpu && !v.last_surface_fallback && v.error.empty() &&
        !snap->pending && snap->error.empty() && !v.settings.overlayMode && native_surface(snap,v.settings,options);
    const bool safeClock=playing && !locked && !picking && !v.freeze && !v.clock_failed &&
        background.speed>0 && background.speed<=4 && rate.to_double()*background.speed<=120 &&
        rate.to_double()*background.speed>=1 && seconds>=0 && seconds*rate.to_double()<1.e12 && inRange;
    const bool pace=scrub_policy::play_route(!interaction && !scrub && v.guide.points.empty(),
        live && (scrub || !request.empty() || !interaction),supported,safeClock);
    if(v.transport && (!pace || !v.transport->update(background,beat))) {
        if(pace && seconds==v.playhead)v.stalled=seconds;
        v.forget();
    }
    if(pace && !v.transport && !v.stalled) {
        if(v.wanted.id)v.forget();
        v.transport=std::make_shared<Transport>(background,rate,beat);
    }
    if(playing){v.playhead=seconds;v.playTick=now;}
    point.sampled_frame=point.frame=frame;point.generation=v.admission.epoch();
    const auto discarded=[&](perf::Row row) noexcept {
        if(!row.ticket.id)return;
        row.event=perf::Event::stale;row.at=perf::ns();row.newer_frame_requested=true;trace.append(row);
    };
    const auto request_frame=[&] {
        if(v.wanted.id && v.wanted.id!=v.submittedId) discarded(v.desiredTrace);
        const auto window=std::uint64_t(std::clamp(12./rate.to_double(),.15,.50)*1e9);
        v.wanted={v.admission.epoch(),++v.requestId,playing?now+window:0,playing};
        v.requested=snap;v.desiredTime=time;point.generation=v.wanted.epoch;
        v.desiredTrace=point;
    };
    if(!v.wanted.id || v.requested!=snap || (!v.transport && v.desiredTime!=time)) request_frame();
    // Invalidate synchronously before the next timeline read; there is no
    // wait for the worker with the previous target to finish.
    auto effective=v.settings;
    if(picking)effective.inspect=true;
    if(v.freeze){effective.inspect=true;effective.mode=0;}
    const int projected=int(std::clamp(std::ceil(view.iw*view.scale()-1e-7),1.,1e9));
    effective.step=effective.inspect?1:preview_scale(effective.resolution,view.iw,projected);
    v.settings.step=effective.step;
    if(effective.step>1 && !effective.mode && !effective.overlayMode && effective.overlayId.empty() &&
       !scrub && v.guide.points.empty() && view.iw%effective.step==0 && view.ih%effective.step==0) {
        if(v.scaleSnapshot.lock()!=snap){v.scalable=reduced_scene(*snap);v.scaleSnapshot=snap;}
        if(v.scalable)effective.renderStep=effective.step;
    }
    // Give the idle worker a clean canvas. Add the overlay only to
    // foreground jobs, after the cache scope and permissions are settled.
    Target pane{w.platform,w.canvas,w.w,w.h};
    Work scope{};
    scope.snap=snap;scope.time=time;scope.options=options;scope.target=pane;
    scope.settings=effective;scope.b=v.b;scope.stamp=v.wanted;
    scope.root=root;scope.project=project;scope.locked=locked;
    scope.scrub=scrub;scope.continuous=continuous;scope.scalar=scalar;scope.second=second;
    scope.target.viewport=effective;
    const bool cacheable=!scrub && snap->error.empty() && !snap->pending && Engine::wsi_cacheable(scope);
    if(v.selection) {
        auto [left,right]=*v.selection;v.selection.reset();v.selection_source.reset();
        const auto range=ram::selection(left,right,rate);
        v.stop_preview();
        if(range.count && cacheable && !effective.inspect && effective.path.empty() &&
           options.preview_quota && resident::predictable(*snap,true)) {
            v.preview=std::make_shared<PreviewJob>();
            v.preview->begin=v.selection_begin;v.preview->range=range;v.use_display=true;
            v.preview_status="RAM preparing 0 / "+std::to_string(range.count);
        } else {
            v.preview_error="RAM preview unavailable for this selection or view";
            v.use_display=false;
        }
    }
    if(v.preview_cpu && v.use_display)scope.options.backend=RenderBackend::cpu;
    scope.display_cache=v.use_display && !playing && !effective.inspect && effective.path.empty() && cacheable;
    const bool automatic=v.idle.enabled && !v.use_display && !v.preview && cacheable && !locked &&
        !effective.inspect && effective.path.empty() && !effective.mode && !picking && !v.freeze &&
        (background.end>0 || background.right>background.left) &&
        options.preview_quota && (options.preview_quota->automatic() || options.preview_quota->configured_history());
    scope.idle_cpu=automatic && v.last_surface_fallback;
    const bool eligible=automatic || scope.display_cache || (v.coverage_enabled && cacheable && native_surface(snap,effective,options));
    const auto prior=v.coverage_context.epoch;
    v.coverage_context.update(scope,eligible);
    if(prior!=v.coverage_context.epoch) {
        v.report.reset();
        if(v.preview && v.submittedId==v.wanted.id) {
            v.forget();v.dirty=true;return;
        }
    }
    scope.coverage_epoch=v.coverage_context.epoch;
    scope.job=v.preview;scope.transport=v.transport;
    const bool foreground=playing || interaction || v.lastAccepted!=v.wanted.id || v.shown!=snap ||
        v.stamp!=time || v.presenting || v.awaiting_present || !v.error.empty();
    v.idle.poll(scope,background,automatic && scope.coverage_epoch,foreground,v.idle_report);
    // Only record cheap timer observations. Resource probes and media
    // checks stay on the idle worker, including when Status is opened.
    v.idle.paused=!v.idle.enabled?"Disabled by REAMIER_VIEWER_IDLE_CACHE":
        playing?"Playing":background.other_playing?"Another project is playing":
        background.underrun?"Recent audio or media underrun (5 s)":
        background.busy?"REAPER busy":locked?"Viewer locked":
        v.preview || v.use_display?"Manual RAM preview":
        picking?"Color picker active":effective.mode || v.freeze?"Comparison or freeze active":
        effective.inspect?"Inspect active":!effective.path.empty()?"Viewer OCIO active":
        !overlay.empty() || effective.overlayMode?"Hide Viewer overlay":
        snap->pending?"Preparing media":!snap->error.empty() || !v.error.empty()?"Viewer render error":
        !cacheable?"View cannot be cached":
        !options.preview_quota || (!options.preview_quota->automatic() &&
            !options.preview_quota->configured_history())?"Preview RAM disabled":
        options.preview_quota->pressured()?"System RAM pressure":
        !automatic?"No timeline or time selection":
        foreground?"Waiting for Viewer to settle":nullptr;
    // Shader preparation is independent of the user's frame cache budget.
    // The host combines all tabs, pending exports and recent audio underruns
    // into background.busy. Only the timer renews the short compiler permit.
    v.pipelines.allow(now,!playing && !background.busy && !locked && !hidden,
        !foreground && !scrub && !v.preview && !w.pointerMask && !v.freeze,
        options.backend!=RenderBackend::cpu && !snap->pending && snap->error.empty() &&
        (!options.preview_quota || !options.preview_quota->pressured()) && idle::gpu_room(options,0));
    if(v.pipelines.update(v.wanted.id,now))w.chromeDirty=true;
    v.playback.begin(playing?meter::Mode::play:v.preview?meter::Mode::ram:meter::Mode::stopped,
        now,rate.to_double()*(playing && background.speed>0?background.speed:1.));
    if(!scrub && v.guide.points.empty() && (v.idle.active || v.preview))scope.bank=v.idle.bank;
    if(v.preview) {
        Progress p;
        if(v.preview->read(p)) {
            if(p.stage==Progress::Stage::failed) {
                const auto range=v.preview->range;
                v.forget();v.coverage_context.reset();v.report.reset();
                if(p.retry_cpu && !v.preview_cpu) {
                    v.preview_cpu=true;v.selection_project=project;v.selection_source=snap;
                    v.preview_status="RAM preview retrying on CPU";
                    v.selection={{frame_time(range.first,rate).to_double(),
                                  frame_time(range.first+ram::Index(range.count),rate).to_double()}};
                } else {
                    v.use_display=false;v.preview_cpu=false;
                    v.preview_error=p.error;v.paint();
                }
                return;
            }
            v.report=p.report;
            if(p.second && !v.reported) {
                v.reported=true;
                clog::emit(clog::Level::info,"viewer","RAM preview preparation",p.second->preparation());
                clog::emit(clog::Level::info,"viewer",p.canvas?"CPU RAM preview handoff":"Vulkan RAM preview submission",p.second->replay());
            }
            const bool looping=p.stage==Progress::Stage::looping;
            const auto range=v.preview->range;
            std::ostringstream label;
            label<<(looping?"RAM loop ":"RAM preparing ")<<p.loaded<<" / "<<range.count;
            if(p.loaded)label<<"  ["<<range.first<<", "<<range.first+ram::Index(p.loaded)<<")";
            if(v.preview_cpu)label<<"  CPU fallback";
            if(looping)label<<"  "<<p.fill_ns/1000000<<" ms";
            if(label.str()!=v.preview_status){v.preview_status=label.str();w.chromeDirty=true;}
            if(looping && p.shown!=v.observed && p.report && p.report->current &&
               p.report->epoch==v.coverage_context.epoch && v.admission.current(v.wanted) &&
               options.preview_quota->limit(ram::tier)) {
                if(p.canvas) {
                    v.missed_paints+=p.shown-v.observed-1;
                    if(perf::Clock::now()>=p.expires || !v.paint(p.canvas->canvas))++v.missed_paints;
                }
                v.playback.preview(p.canvas?perf::ns():p.presented,p.shown-v.missed_paints,
                                   p.skipped+v.missed_paints);
                v.observed=p.shown;
            }
        }
    }
    using namespace reamier::host::source_loading;
    if(const auto loading=at(snap->viewer_sources,time,Clock::now(),snap->scene.bake_owner)) {
        const auto elapsed="  "+std::to_string(std::max(0LL,loading->seconds))+" s";
        const bool seeking=!playing && (v.shown!=snap || v.stamp!=time || v.lastAccepted!=v.wanted.id);
        switch(loading->stage) {
        case Stage::queued: v.set_source_status("Original: Queued"+elapsed); break;
        case Stage::opening: v.set_source_status("Opening original"+elapsed); break;
        case Stage::ready: v.set_source_status(seeking?"Reading original frame":"Original: Ready"); break;
        case Stage::failed: v.set_source_status("Original: Failed - see Status",true); break;
        case Stage::audio_only: v.set_source_status({}); break;
        }
    } else v.set_source_status({});
    v.refresh_meter(now);
    if(w.chromeDirty)v.paint(); // Chrome is independent of canvas pixels.
    auto observed=v.presenter.try_take();
    if(observed)v.presenting=false;
    else if(auto reply=v.worker.try_take()) {
        if(auto* end=std::get_if<requests::ClockEnd>(&*reply)) {
            v.collect();
            if(v.admission.current(end->stamp)) {
                v.clock_failed=end->failed;
                if(v.transport && v.transport->last==seconds && !v.scrub)v.stalled=seconds;
                v.forget();return;
            }
        } else observed.emplace(std::move(std::get<Done>(*reply)));
    }
    if(observed && observed->scrub_end) {
        if(v.admission.current(observed->stamp)) {
            if(observed->scrub_failed)v.scrub_fallback=v.scrub;
            v.forget();return;
        }
        observed.reset();
    }
    if(auto& done=observed;done){
        auto& completed=done->trace;
        auto& r=done->result;
        const auto finish=[&](perf::Event result) noexcept {
            if(!completed.ticket.id) return;
            completed.event=result;completed.at=perf::ns();
            completed.newer_frame_requested=done->stamp.id!=v.wanted.id;
            trace.append(completed);
        };
        // For a native submission already admitted, a later-than-deadline UI
        // observation is not itself a second presentation. Context/mode/ID
        // checks still prevent it modifying UI for a replacement request.
        const auto acceptanceClock=r.gpu?std::min(now,done->stamp.deadline):now;
        const bool accepted=!done->cancelled && requests::admissible(done->stamp,v.wanted,v.lastAccepted,acceptanceClock);
        if(completed.ticket.id) {
            completed.result_observed=true;
            completed.direct_api_ok=r.gpu;completed.surface_attempt=r.surface_attempt;
            completed.route=r.diagnostic.active_backend=="vulkan-hardware"?perf::Route::vulkan_hardware:
                            r.diagnostic.active_backend=="vulkan-software"?perf::Route::vulkan_software:
                            r.diagnostic.active_backend=="cpu"?perf::Route::cpu:perf::Route::unreported;
        }
        if(!accepted) finish(perf::Event::stale);
        else if(r.completed) v.awaiting_present.emplace(std::move(*done));
        else if(done->readback_retry || done->busy){
            if(done->readback_retry)v.coverage_context.reset();
            if(done->fallback)v.fallback=std::move(done->fallback);
            if(done->stamp.id==v.wanted.id) v.submittedId=0;
            finish(perf::Event::busy);
        } else if(done->error) {
            v.coverage_context.reset();
            v.lastAccepted=done->stamp.id;
            if(!v.have_failure) clog::emit(clog::Level::error,"viewer","frame failed",
                done->snap->error.empty()?"Renderer or viewing transform failed; see Viewer footer":"Current snapshot is invalid; see Status");
            v.have_failure=true;
            try {std::rethrow_exception(done->error);}
            catch(const std::exception& e){v.error=e.what();}
            catch(...){v.error="Unknown Viewer rendering failure";}
            v.paint();finish(perf::Event::failed);
        } else {
            v.lastAccepted=done->stamp.id;
            if(r.report && v.idle.active)v.idle_report=r.report;
            else v.report=r.report;
            if(playing) {
                if(r.idle_hit) {
                    ++v.idle_hits;++v.play_hits;
                    v.idle_decodes+=r.decode.cpu+r.decode.original+r.decode.gpu;
                    v.idle_composes+=r.composed;
                } else ++v.play_misses;
            }
            v.latest_original_frames=r.diagnostic.original_decode_frames;
            v.latest_worker_frames=r.diagnostic.source_worker_frames;
            v.latest_ready_hits=r.diagnostic.source_ready_hits;
            v.shown=done->snap;v.stamp=done->time;
            const int route=r.gpu?1:0;
            if(route!=v.presented || v.have_failure) clog::emit(clog::Level::info,"viewer",
                r.gpu?"direct Vulkan surface presented":"working frame sent to display",safe_backend(r.diagnostic.active_backend));
            v.presented=route;v.have_failure=false;v.last_packed=r.gpu && r.packed;
            const bool ram=r.gpu && r.ram_replay;
            if(ram && !v.last_ram_replay)clog::emit(clog::Level::trace,"viewer","RAM replay accepted",
                                                   "Reused exact display frame; no new decode or composition");
            v.last_ram_replay=ram;
            const bool fallback=r.surface_attempt && !r.gpu;
            if(fallback && !v.last_surface_fallback) clog::emit(clog::Level::warning,"viewer",
                "direct surface unavailable","Using CPU display transfer; renderer may still be Vulkan");
            v.last_surface_fallback=fallback;
            if(r.diagnostic.active_backend!=v.last_render_backend) {
                v.last_render_backend=r.diagnostic.active_backend;
                clog::emit(clog::Level::info,"viewer","renderer backend",safe_backend(v.last_render_backend));
            }
            if(r.decode.cpu && !v.have_decode) {
                clog::emit(clog::Level::info,"viewer","MLT source frames decoded",
                    "Accepted Viewer request read count="+std::to_string(r.decode.cpu));
                v.have_decode=true;
            }
            if(playing && r.diagnostic.source_worker_frames && !v.have_playback_buffer) {
                clog::emit(clog::Level::info,"viewer","Original playback buffer",
                    "Worker decoded="+std::to_string(r.diagnostic.source_worker_frames)+
                    " ready hits="+std::to_string(r.diagnostic.source_ready_hits)+
                    " joined="+std::to_string(r.diagnostic.source_joins)+
                    " bytes="+std::to_string(r.diagnostic.source_buffer_bytes));
                v.have_playback_buffer=true;
            }
            if(r.decode.original && !v.have_original_decode) {
                clog::emit(clog::Level::info,"viewer","Original frames decoded",
                    "Accepted Viewer request read count="+std::to_string(r.decode.original));
                v.have_original_decode=true;
            }
            if(r.decode.gpu && !v.have_gpu_decode) {
                clog::emit(clog::Level::trace,"viewer","GPU decode work observed",
                    "Accepted Viewer request job count="+std::to_string(r.decode.gpu));
                v.have_gpu_decode=true;
            }
            v.error.clear();v.image=std::move(r.image);v.gpu=r.gpu;v.chips=std::move(r.chips);
            if(v.freeze && v.image){v.b=v.image;v.freeze=false;v.settings.mode=1;v.dirty=true;}
            const auto& pixels=r.cached && !r.cached->canvas.empty()?r.cached->canvas:r.pixels;
            completed.frame_to_paint=!pixels.empty();
            std::optional<perf::Sample> painted;
            if(completed.ticket.id) painted.emplace();
            bool submitted;
            {perf::Scope paint_call(perf::Stage::native_paint_api,painted?&*painted:nullptr);submitted=v.paint(pixels);}
            if(playing)v.playback.present(r.gpu?completed.present_end:perf::ns(),
                                         r.gpu || submitted,completed.generation,0,completed.frame);
            if(painted) completed.phases[unsigned(perf::Stage::native_paint_api)]=
                painted->read()[unsigned(perf::Stage::native_paint_api)];
            finish(perf::Event::accepted);
        }
    }
    if(moved && v.settings.inspect)v.paint();
    if(v.awaiting_present && !v.presenting){
        std::optional<Done> replaced;
        if(v.presenter.try_submit(std::move(*v.awaiting_present),replaced)){
            v.awaiting_present.reset();v.presenting=true;
        }
    }
    // A slow transport can hold one time longer than the deadline. Renew
    // only after observing any successful presentation for this tick.
    if(!v.transport && requests::needs_renewal(v.wanted,v.lastAccepted,now)) request_frame();
    if(!v.presenting && !v.awaiting_present && v.submittedId!=v.wanted.id){
        auto row=v.desiredTrace;
        if(row.ticket.id) row.submitted=perf::ns();
        Work ordinary=std::move(scope);
        ordinary.target.guide=v.guide;
        if(!v.guide.points.empty())ordinary.display_cache=false;
        if((!coords.empty() || transform) && (live || (scrub && !scrub->motion))) {
            auto projection=std::make_shared<drag::Projection>();
            projection->effect=stageId;
            projection->transform=bool(transform);
            if(transform && transform->insert && scrub && scrub->insert &&
               scrub->id==transform->id && scrub->type==transform->type &&
               scrub->insert->service=="reamier.transform")projection->effect=scrub->effect;
            if(scrub && scrub->effect==stageId)
                projection->fields=drag::bindings(background.guideBinding,token,coords.size());
            projection->coords=std::move(coords);
            ordinary.projection=std::move(projection);
        }
        ordinary.stamp=v.wanted;ordinary.trace=row;
        // The UI is the only writer of latest. Bound queue retirement by
        // the published heartbeat, never by the longer request window alone.
        if(ordinary.transport)ordinary.stamp.deadline=std::min(ordinary.stamp.deadline,
            ordinary.transport->latest.at+Transport::horizon-1);
        ordinary.job=v.preview;
        ordinary.display_cache=ordinary.display_cache && v.coverage_context.epoch;
        ordinary.coverage_epoch=v.coverage_context.epoch;
        const bool retry=v.fallback && v.fallback->stamp.id==v.wanted.id;
        if(!retry)v.fallback.reset();
        std::optional<Work> replaced;
        if(v.worker.try_submit(retry?std::move(*v.fallback):std::move(ordinary),replaced)){
            v.submittedId=v.wanted.id;v.fallback.reset();
            if(row.ticket.id && !retry){row.event=perf::Event::submitted;row.at=perf::ns();trace.append(row);}
            if(replaced)discarded(replaced->trace);
        }else event(perf::Event::busy);
    }else event(v.lastAccepted==v.wanted.id?perf::Event::repeat:perf::Event::busy);

}
DiskStats disk_stats() { return session ? session->idle.stats : DiskStats{}; }
std::string native_history_coverage(void* project,double left,double right,int pixels,const char* known,
                                    reamier::ruler::Ranges* ranges) {
    namespace coverage=native_coverage;
    static_assert(coverage::max_width==8192);
    if(!session || session->closing || session->window.close)return "closed";
    const auto& v=*session;
    if(!v.coverage_enabled && !v.use_display && !v.idle.active)return "off";
    const auto& key=v.coverage_context;
    if(!key.epoch || key.project!=project || !project || key.snapshot.expired() ||
       v.window.dirty || v.window.canvas!=key.canvas || v.window.w!=key.w || v.window.h!=key.h)
        return "unavailable";
    if(!std::isfinite(left) || !std::isfinite(right-left) || !(left<right) ||
       pixels<1 || pixels>coverage::max_width)return "unavailable";
    const auto live=v.coverage->read(key.epoch);
    const auto report=key.display_cache?v.report:v.idle.latest(v.idle_report,key.epoch);
    const bool display=key.display_cache || (v.idle.active && (!v.coverage_enabled || report));
    if(display) {
        const auto& quota=key.options.preview_quota;
        if(!quota || !quota->limit(ram::tier) || quota->used(ram::tier)>quota->limit(ram::tier))
            return "unavailable";
        if(!report || report->epoch!=key.epoch || !report->current)return "waiting";
    } else {
        if(!live || live->state==coverage::State::waiting)return "waiting";
        if(live->state!=coverage::State::ready)return "unavailable";
    }
    const bool gpu=live && live->state==coverage::State::ready;
    auto token=std::to_string(key.epoch)+":"+std::to_string(gpu?live->serial:0);
    if(display)token+=":"+std::to_string(report->serial);
    // Keep the public N1 RAM/GPU wire format intact. Only the native ruler
    // has a third tier for images which still require a disk read.
    const auto& persisted=v.idle.saved;
    const bool have_disk=ranges && v.idle.active && persisted && persisted->epoch==key.epoch;
    if(have_disk)token+=":d"+std::to_string(persisted->serial);
    if(known && token==known)return "same";
    std::string result=ranges ? token : "N1 "+token+" "+(display?"ready":live->ramPending?"copying":live->ramEnabled?"ready":"off")+"\n";
    // Each producer owns sorted disjoint ranges. Merge them again after
    // projection, since two frames can cover the same timeline pixel.
    auto tier=[&](char discriminator,const auto& visit) {
        std::optional<coverage::Span> pending;
        const auto output=[&] {
            // The native ruler consumes the exact same projected runs as
            // the Lua API, without serializing or reparsing a text packet.
            if(ranges) {
                (discriminator=='g'?ranges->gpu:discriminator=='d'?ranges->disk:ranges->ram).emplace_back(pending->a,pending->b);
                return;
            }
            result+=discriminator;
            result+='\t';result+=std::to_string(pending->a);
            result+='\t';result+=std::to_string(pending->b);result+='\n';
        };
        visit([&](coverage::Span cell) {
            if(pending && cell.a<=pending->b)pending->b=std::max(pending->b,cell.b);
            else {if(pending)output();pending=cell;}
        });
        if(pending)output();
    };
    auto frames=[&](const auto& list,char name){
        tier(name,[&](const auto& emit){
            for(unsigned i=0;i<list.count;++i)
                if(auto cell=coverage::project(list.time[i],key.rate,left,right,pixels))emit(*cell);
        });
    };
    if(gpu)frames(live->gpu,'g');
    const auto project_spans=[&](const ram::Report& snapshot,char channel) {
        tier(channel,[&](const auto& emit){
            for(const auto& span:snapshot->spans) {
                const double a=std::max(left,frame_time(span.first,key.rate).to_double());
                const double b=std::min(right,frame_time(span.second,key.rate).to_double());
                if(a<b)emit({int(std::floor((a-left)/(right-left)*pixels)),int(std::ceil((b-left)/(right-left)*pixels))});
            }
        });
    };
    if(!display)frames(live->ram,'r');
    else project_spans(report,'r');
    if(have_disk)project_spans(persisted,'d');
    if(display && !report->current)return "waiting";
    return result;
}
void start_performance_capture(){trace.start();}
std::string save_performance_capture(const char* resource) {
    if(session)session->collect();
    trace.stop();
    if(!trace.size()) return "No Viewer trace captured. Use Start Viewer performance capture first.";
    const auto dir=std::filesystem::u8path(resource)/"ReaMier"/"ViewerTraces";
    std::filesystem::create_directories(dir);
    const auto name=std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    auto destination=dir/("viewer-"+name);
    for(unsigned i=1;!std::filesystem::create_directory(destination);++i)
        destination=dir/("viewer-"+name+"-"+std::to_string(i));
    const auto file=destination/"trace.csv";
    std::ofstream out(file,std::ios::out);
    if(!out) throw std::runtime_error("Cannot open a new Viewer trace file");
    out.imbue(std::locale::classic());perf::csv(trace,out);out.close();
    if(!out) throw std::runtime_error("Failed to write Viewer trace");
    return "Saved "+std::to_string(trace.size())+(trace.full()?" bounded entries (capture reached capacity):\n":" entries:\n")+file.u8string();
}
}
