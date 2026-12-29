// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.hpp"
#include "viewer_archive.hpp"
#include "command_log.hpp"
#include "viewer_decode_trace.hpp"
#include "viewer_perf_export.hpp"
#include "viewer_requests.hpp"
#include "viewer_resident_sources.hpp"
#include "system_memory.hpp"
#include "reamier/native_coverage.hpp"
#include <cstdlib>
#include <limits>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <cctype>
#ifdef REAMIER_VIEWER_OCIO
#include <OpenColorIO/OpenColorIO.h>
#endif
namespace rv {
using namespace reamier;
namespace {
using Snapshot=std::shared_ptr<const host::PreparedProject>;
perf::Capture trace;
// Map final canvas coordinates back to the selected effect input.
std::optional<Affine> guideMatrix(const host::PreparedProject& project,Time time,const std::string& id) {
    const auto& scene=project.scene;
    ParameterEvaluator automation=[&](const std::string& fx,const std::string& key,Time t)->std::optional<double> {
        for(const auto& value:project.automation)
            if(value.effect_id==fx && value.parameter_id==key) return value.sample(t.to_double()*scene.frame_rate.to_double());
        return {};
    };
    Affine result=identity_affine;
    auto scan=[&](const std::vector<Effect>& effects,bool active) {
        for(const auto& fx:effects) {
            if(!fx.enabled) continue;
            if(fx.id==id) active=true;
            else if(active && fx.service=="reamier.transform")
                result=compose(result,transform_matrix(evaluate_effect(fx,time,automation)));
        }
        return active;
    };
    for(const auto& track:scene.tracks) {
        if(!track.enabled) continue;
        bool found=false;
        for(const auto& clip:track.clips) {
            if(!clip.enabled || !clip.range.contains(time) || !scan(clip.effects,false)) continue;
            if(clip.kind!=LayerKind::adjustment) result=compose(result,parent_matrix(scene,clip,time,automation));
            found=true;
            break;
        }
        if(!scan(track.effects,found)) continue;
        auto parent=track.folder;
        for(int depth=0;!parent.empty();++depth) {
            if(depth>=48) return {};
            auto it=std::find_if(scene.tracks.begin(),scene.tracks.end(),[&](const auto& t){return t.id==parent;});
            if(it==scene.tracks.end() || !it->enabled) return {};
            scan(it->effects,true);
            parent=it->folder;
        }
        return result;
    }
    return {};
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
struct Progress {
    enum class Stage { filling,looping,finished,failed };
    Stage stage=Stage::filling;
    ram::Report report;
    ram::Saved canvas;
    std::uint64_t loaded=0,shown=0,skipped=0;
    ram::Index index=0;
    std::string error;
};
// The REAPER timer never joins a renderer or waits for the playback clock.
struct PreviewJob {
    ram::Range range;
    bool idle=false;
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
struct Result {
    std::vector<unsigned> pixels;
    std::shared_ptr<Image> image;
    bool gpu=false, surface_attempt=false,ram_replay=false,packed=false;
    RendererDiagnostics diagnostic;
    decode_trace::Work decode;
    DisplayChips chips;
    CompletedPreview completed;
    ram::Report report;
    ram::Saved cached;
    bool display_hit=false;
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
    // Keep the new display history off until the Viewer issues scoped preview jobs.
    bool display_cache=false;
    std::shared_ptr<PreviewJob> job;
    bool replay_only=false;
};
struct Done {
    Snapshot snap;
    Time time;
    requests::Stamp stamp;
    perf::Row trace;
    Result result;
    std::exception_ptr error;
    bool cancelled=false,busy=false,readback_retry=false;
    std::optional<Work> fallback;
};
// Ignore offline paths; these already do not drive Viewer presentation.
bool same_options(const RendererOptions& a,const RendererOptions& b) {
    return a.backend==b.backend && a.allow_software_vulkan==b.allow_software_vulkan &&
        a.software_only==b.software_only && a.tile_rows==b.tile_rows &&
        a.buffer_limit==b.buffer_limit && a.preview_bytes==b.preview_bytes && a.preview_quota==b.preview_quota && a.heap_quota==b.heap_quota &&
        a.disk_bytes==b.disk_bytes && a.auto_preview_ram==b.auto_preview_ram && a.compress_preview==b.compress_preview && a.preview_divisor==b.preview_divisor &&
        a.workers==b.workers && a.parallel_bytes==b.parallel_bytes;
}
bool native_surface(const Snapshot& snap,const Settings& s,const RendererOptions& opts,bool readback=false) {
    const bool neutral=!s.raw && s.path.empty() && snap->scene.ocio_config.empty() && !s.roi &&
        !s.exposure && s.gamma==1 && s.zoom==1 && !s.overscan && !s.panX && !s.panY &&
        snap->scene.profile(snap->scene.bake_owner).space!=4;
    return !readback && direct(!s.channel,!s.mode,neutral,s.inspect) && opts.backend!=RenderBackend::cpu;
}
struct ViewerCancelled {};
struct ViewerLeaseBusy {};
bool history_enabled() {
    const auto* value=std::getenv("REAMIER_VIEWER_GPU_HISTORY");
    return value && std::string_view(value)=="1";
}
bool ram_history_enabled() {
    const auto* value=std::getenv("REAMIER_VIEWER_RAM_HISTORY");
    return value && std::string_view(value)=="1";
}
struct ResidentContext {
    std::weak_ptr<const host::PreparedProject> snapshot;
    std::optional<std::vector<resident::Source>> stamps;
    bool unsafe=false,reopen=false;
    std::uint64_t epoch=0,revision=0;
    bool active=false;
    void* root=nullptr;
    void* project=nullptr;
    void* platform=nullptr;
    uintptr_t canvas=0;
    int width=0,height=0;
    unsigned color=0;
    std::uint64_t coverage_epoch=0;
    bool locked=false;
    bool validate(const Snapshot& snap) {
        try {
            auto now=resident::sources(*snap);
            if(!now || (stamps && *stamps!=*now)) {
                unsafe=true;
                // If a previously certified stand-in changed (including an
                // inode replacement with the same mtime), drop the old
                // decoder too before asking the normal renderer to retry.
                reopen=bool(stamps);
            } else if(!stamps)stamps=std::move(now);
        } catch(...) {unsafe=true;} // optional result, not a render error
        if(unsafe)active=false;
        return !unsafe;
    }
    std::uint64_t scope(const Work& w,bool eligible) {
        if(!eligible) {active=false;return 0;}
        if(snapshot.lock()!=w.snap || revision!=w.snap->revision) {
            snapshot=w.snap;revision=w.snap->revision;
            stamps.reset();unsafe=false;active=false;reopen=false;
            if(!resident::predictable(*w.snap,w.display_cache))unsafe=true;
        }
        if(unsafe || !validate(w.snap) || epoch==std::numeric_limits<std::uint64_t>::max())return 0;
        if(!active || w.root!=root || w.project!=project || w.target.platform!=platform ||
           w.target.canvas!=canvas || w.target.w!=width || w.target.h!=height ||
           w.settings.colorRevision!=color || w.locked!=locked || w.coverage_epoch!=coverage_epoch) {
            ++epoch;active=true;
            root=w.root;project=w.project;platform=w.target.platform;canvas=w.target.canvas;
            width=w.target.w;height=w.target.h;color=w.settings.colorRevision;locked=w.locked;coverage_epoch=w.coverage_epoch;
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
    ram::Cache display_frames;
    ram::Archive archive;
    std::unique_ptr<Renderer> renderer;
    std::shared_ptr<Image> cache;
    Snapshot previous;
    Time previousTime{};
    std::shared_ptr<const ColorDisplay> display;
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
        const auto cancelled=[&]{return !admission.current(ticket);};
        const auto stop=[&]{if(cancelled()) throw ViewerCancelled{};};
        stop();
        perf::Scope worker(perf::Stage::worker);
        Result result;
        if(!snap->error.empty()) throw std::runtime_error(snap->error);
        host::sample_preview_ram(opts.preview_quota);
        stop();
        const bool surface=native_surface(snap,s,opts,work.force_readback);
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
        const bool display8=work.display_cache && !work.force_readback && work.coverage_epoch &&
            opts.preview_quota && opts.preview_quota->limit(ram::tier);
        auto scope=resident.scope(work,(display8 || (enable_history && surface)) && wsi_cacheable(work));
        if(std::exchange(resident.reopen,false)) {init();scope=0;}
        auto history=surface?scope:0;
        const auto display_epoch=display8 && scope?work.coverage_epoch:0;
        display_frames.scope(display_epoch,opts.preview_quota);
        archive.configure(display_epoch,opts.preview_quota,opts.disk_bytes/4,opts.compress_preview);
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
                    saving=display_frames.reserve(surface?snap->scene.width:target.w,surface?snap->scene.height:target.h,
                        work.job?work.job->range.first:-1,index);
                } catch(const std::bad_alloc&) {}
            }
        }
        if(work.job && !hit && !saving)
            throw std::runtime_error(!display_epoch?"RAM preview unavailable for this view":"Preview RAM full");
        if(hit && !surface && hit->canvas.empty())hit.reset();
        if(hit && surface && hit->gpu.rgba.empty())hit.reset();
        if(work.replay_only && !hit)throw std::runtime_error("RAM preview evicted");
        const auto save=[&] {
            if(!display_epoch)return;
            const bool live=!cancelled() && (!ticket.playing || perf::ns()<=ticket.deadline);
            if(!live || !resident.validate(snap)) {
                if(!resident.active){display_frames.clear();clear_coverage();}
                throw ViewerCancelled{};
            }
            if(saving && saving->valid() && display_frames.commit(index,saving,live,true)) {
                hit=saving;
                if(!work.job && surface && archive.enabled()) {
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
            result.diagnostic=std::move(next);
        };
        if(hit && !surface) {
            save();
            result.display_hit=true;
            result.chips={std::make_shared<ColorDisplay>(s),s,snap->scene.profile(snap->scene.bake_owner).space,false};
            return result;
        }
        Scene scene=snap->scene;
        const auto original_cancel=scene.cancelled;
        scene.cancelled=[&admission,ticket,original_cancel]{
            return !admission.current(ticket) || (original_cancel && original_cancel());
        };
        scene.snapshot=snap;scene.preview_history=true;scene.placebo_finish=false;
        if(ticket.playing && !hit && !older) {
            scene.playback_clock=admission.clock();
            scene.playback_epoch=ticket.epoch;
        }
        scene.preview_coverage_epoch=history?work.coverage_epoch:0;
        scene.float_baked=snap->preview_float;scene.baked=snap->preview_bake;
        double fps=scene.frame_rate.to_double();
        scene.animation=[snap,fps](const std::string& id,const std::string& name,Time t)->std::optional<double>{
            for(auto& a:snap->automation) if(a.effect_id==id && a.parameter_id==name) return a.sample(t.to_double()*fps);
            return std::nullopt;
        };
        auto apply=[&](auto& effects){
            for(auto& fx:effects) for(auto& a:snap->automation) if(a.effect_id==fx.id)
                if(auto v=a.sample(time.to_double()*fps)) fx.parameters[a.parameter_id]=*v;
        };
        {perf::Scope prepare(perf::Stage::scene_prepare);
        for(auto& track:scene.tracks){
            apply(track.effects);
            for(auto& c:track.clips) if(c.owner.empty() && c.range.contains(time)) apply(c.effects);
        }
        }
        if(surface){
            result.surface_attempt=true;
            scene.preview_overlay_id=s.overlayId;
            scene.preview_overlay_mode=s.overlayMode;
            DisplayTransfer bytes{};
            if(display_epoch) {
                bytes.replay=hit?&hit->gpu:older.get();
                bytes.packed=true;
                bytes.require_copy=bool(work.job);
                if(saving && !older)bytes.capture=&saving->gpu;
                if(older && saving) {
                    try {saving->gpu.rgba=older->rgba;}catch(const std::bad_alloc&){saving.reset();}
                }
            }
            result.completed=renderer->complete_preview(scene,time,history,enable_ram_history && !ticket.playing,bytes);
            if(history && !resident.validate(snap) && std::exchange(resident.reopen,false)){
                clear_coverage();
                display_frames.clear();hit.reset();saving.reset();
                if(display_epoch)throw ViewerCancelled{};
                history=0;scene.preview_coverage_epoch=0;
                // Retire scratch/resident lease before a device/decoder
                // change. One normal retry; the unsafe snapshot won't
                // retain history again, even if the path still resolves.
                result.completed={};
                stop();
                observe();
                init();
                result.diagnostic=renderer->diagnostics();
                result.completed=renderer->complete_preview(scene,time);
            }
            observe();
            if(result.completed) {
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
            if(work.job)throw std::runtime_error("Vulkan display unavailable");
            hit.reset();saving.reset();
        }
        clear_coverage();
        result.surface_attempt=result.surface_attempt || work.force_readback;
        stop();
        if(ticket.playing && perf::ns()>ticket.deadline)
            throw ViewerCancelled{};
        if(!cache || snap!=previous || time!=previousTime){
            auto a=std::make_shared<Image>();
            a->w=scene.width;a->h=scene.height;a->space=scene.profile(scene.bake_owner).space;
            scene.capture=[a](std::vector<float> pixels){a->data=std::move(pixels);};
            renderer->render(scene,time);
            observe();
            if(a->data.size()!=size_t(a->w)*a->h*4) throw std::runtime_error("No working-space pixels");
            previous=snap;previousTime=time;cache=std::move(a);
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
        View view{target.w,target.h,a.w,a.h,s.zoom,s.panX,s.panY,s.overscan};
        result.pixels.resize(size_t(view.w)*view.h,0x121417);
        int cut=int(s.wipe*view.w);
        for(int y=0;y<view.h;y++)for(int x=0;x<view.w;x++){
            auto [u,v]=view.source(x,y);
            if(!inside(0,a.w,u) || !inside(0,a.h,v))continue;
            auto& out=result.pixels[size_t(y)*view.w+x];
            if(s.roi && (!inside(s.x0,s.x1,u) || !inside(s.y0,s.y1,v)))continue;
            int k=side(s.mode,x,cut);
            auto pixel=select(k,a.at(u,v),k?b->at(u,v):Pixel{});
            out=display->color(pixel,a.space,s,k==2);
            if(s.mode==2 && x==cut)out=0xffba45;
        }
        stop();
        if(!surface && saving) {
            try {saving->canvas=result.pixels;}catch(const std::bad_alloc&){saving.reset();}
        }
        if(!surface)save();
        target.guide.paint(view.w,view.h,[&](int left,int top,int right,int bottom){
            for(int y=top;y<bottom;++y) for(int x=left;x<right;++x)
                result.pixels[size_t(y)*view.w+x]=0x00ffff;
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
    const bool measured=done.trace.ticket.id!=0;
    std::optional<perf::Sample> sample;
    if(measured){
        sample.emplace();
        if(!done.trace.begin)done.trace.begin=perf::ns();
    }
    {
        perf::Binding bind(sample?&*sample:nullptr);
        try { done.result=engine.draw(req,admission); }
        catch(const ViewerCancelled&) {done.cancelled=true;}
        catch(const ViewerLeaseBusy&) {done.busy=true;}
        catch(const RenderError& e) {done.cancelled=e.code()==RenderErrorCode::cancelled;done.error=std::current_exception();}
        catch(...) {done.error=std::current_exception();}
    }
    if(measured){
        done.trace.finished=perf::ns();
        done.trace.resident_viewer_hit=done.result.completed.replayed();
        add_phases(done.trace,sample->read());
    }
    if(req.force_readback && !done.busy){
        done.result.decode.original=decode_trace::sum(req.previous_decode.original,done.result.decode.original);
        done.result.decode.cpu=decode_trace::sum(req.previous_decode.cpu,done.result.decode.cpu);
        done.result.decode.gpu=decode_trace::sum(req.previous_decode.gpu,done.result.decode.gpu);
    }
    if(done.result.completed || (done.busy && req.force_readback))
        done.fallback.emplace(std::move(req));
    return done;
}
Done present_work(Done done,requests::Admission& admission) noexcept {
    auto& r=done.result;
    const auto stamp=done.stamp;
    const auto expired=[&]{return !admission.current(stamp) || (stamp.playing && perf::ns()>stamp.deadline);};
    std::optional<perf::Sample> sample;
    if(done.trace.ticket.id) sample.emplace();
    {
        perf::Binding bind(sample?&*sample:nullptr);
        if(!expired()){
            perf::Scope display_call(perf::Stage::direct_present_api);
            // The lease releases immediately after transfer completion, even
            // if swapchain presentation fails. It does not escape this worker.
            try {
                r.ram_replay=r.completed.replayed_from_ram();
                r.gpu=std::move(r.completed).consume([&](VulkanPreview view,int w,int h){
                    r.packed=view.packed_rgba8;
                    return present(done.fallback->target,view,w,h,[&]{return admission.commit(stamp,perf::ns());});
                });
            } catch (...) { r.gpu=false; }
        }
        r.completed={};
    }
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
// A UI namespace, independent of the presentation ticket epoch (ordinary
// seeks invalidate tickets but must not hide committed frames of this scope).
std::uint64_t next_coverage_epoch=0;
struct CoverageContext {
    std::uint64_t epoch=0;
    std::weak_ptr<const host::PreparedProject> snapshot;
    void* root=nullptr;void* project=nullptr;void* platform=nullptr;
    uintptr_t canvas=0;
    int w=0,h=0;
    unsigned color=0;
    bool locked=false;
    RendererOptions options;
    Time rate{};
    void reset(){epoch=0;}
    void update(const Work& work,bool eligible) {
        if(!eligible){reset();return;}
        const auto& target=work.target;
        if(epoch && snapshot.lock()==work.snap && root==work.root && project==work.project &&
           locked==work.locked && platform==target.platform && canvas==target.canvas && w==target.w &&
           h==target.h && color==work.settings.colorRevision && same_options(options,work.options))return;
        if(next_coverage_epoch==std::numeric_limits<std::uint64_t>::max()){reset();return;}
        epoch=++next_coverage_epoch;snapshot=work.snap;root=work.root;project=work.project;locked=work.locked;
        platform=target.platform;canvas=target.canvas;w=target.w;h=target.h;color=work.settings.colorRevision;
        options=work.options;rate=work.snap->scene.frame_rate;
    }
};
struct Session {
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
    void trace_scope(int next) {
        if(scope_status==next) return;
        scope_status=next;
        const char* detail=next==0?"Workspace or docker hidden":next==1?"Viewer closed":
             next==2?"No current project snapshot":next==3?"Invalid or oversized canvas":
             next==4?"Current editor selected":"Pinned Viewer selected";
        clog::emit(clog::Level::trace,"viewer",next<=3?"presentation skipped":"presentation target",detail);
    }

    Window window;
    Settings settings;
    DisplayChips chips;
    std::string projectPath,projectDisplay,projectView;
    requests::Admission admission;
    bool coverage_enabled=history_enabled() || ram_history_enabled();
    CoverageContext coverage_context;
    std::shared_ptr<native_coverage::Mailbox> coverage=coverage_enabled?std::make_shared<native_coverage::Mailbox>():nullptr;
    // Declared after admission and window so the renderer is stopped before
    // either disappears, including plugin unload. Engine lives on this worker.
    requests::Worker<Work,Done> worker{[engine=Engine{history_enabled(),ram_history_enabled(),coverage},&gate=admission](Work w) mutable {
        auto done=render_work(engine,std::move(w),gate);
        // During playback consume the single lease immediately, outside the
        // renderer lock. present_work rechecks the epoch after the GPU copy.
        // Stopped requests still require UI confirmation of the exact caret.
        if(requests::fast_present(done.stamp,bool(done.result.completed)))
            return present_work(std::move(done),gate);
        return done;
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
    bool closing=false,reopen=false,reopenFlip=false;
    void forget() {
        admission.invalidate();wanted={};requested.reset();playhead.reset();playTick=0;
        awaiting_present.reset();fallback.reset();
    }
    std::shared_ptr<Image> image,b;
    void* owner=nullptr;
    void* source=nullptr;
    Snapshot shown;
    RenderBackend currentBackend=RenderBackend::automatic;
    Time stamp{};
    bool flip=false;
    bool dirty=true,freeze=false,gpu=false,locked=false;
    int oldX=0,oldY=0,buttons=0,anchorX=0,anchorY=0;
    std::string error,guideRequest,sampleStatus,pickToken,pickStatus;
    Guide guide;
    bool dragging=false;
    int dragIndex=-1;
    void input(int iw,int ih,bool picking){
        auto& s=settings;auto& w=window;
        for(char key:w.keys){
            switch(std::tolower(static_cast<unsigned char>(key))){
            case 'p':continue; // Sampling is handled before navigation.
            case 'f':s.zoom=1;s.panX=s.panY=s.overscan=0;break;
            case '1':s.overscan=0;s.zoom=std::max(double(iw)/w.w,double(ih)/w.h);break;
            case '+':case '=':s.zoom=std::min(64.,s.zoom*1.25);break;
            case '-':s.zoom=std::max(.02,s.zoom/1.25);break;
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
            case 'u':s.raw=!s.raw;break;
            case 'e':case 'g':case 'o':edit(s,char(std::tolower(static_cast<unsigned char>(key))));break;
            case 27:if(dragging) dragging=false;else w.close=true;break;
            }
            dirty=true;
        }
        w.keys.clear();
        if(!picking && w.buttons && w.my>=0 && w.my<w.h){
            if((w.buttons&2) && (buttons&2)){s.panX+=w.mx-oldX;s.panY+=w.my-oldY;dirty=true;}
            if((w.buttons&1) && !dragging){
                if(s.roi){
                    View view{w.w,w.h,iw,ih,s.zoom,s.panX,s.panY,s.overscan};
                    auto [x,y]=view.source(w.mx,w.my);
                    if(!(buttons&1)){anchorX=x;anchorY=y;}
                    s.x0=std::clamp(std::min(anchorX,x),0,iw);s.x1=std::clamp(std::max(anchorX,x)+1,0,iw);
                    s.y0=std::clamp(std::min(anchorY,y),0,ih);s.y1=std::clamp(std::max(anchorY,y)+1,0,ih);
                }else s.wipe=std::clamp(double(w.mx)/w.w,0.,1.);
                dirty=true;
            }
        }
        buttons=w.buttons;oldX=w.mx;oldY=w.my;
    }
    void paint(const std::vector<unsigned>& pixels={}){
        auto& s=settings;auto& w=window;
        chrome::State ui;
        ui.mode=s.mode;ui.channel=s.channel;ui.stored=bool(b);
        ui.roi=s.roi;ui.inspect=s.inspect;ui.overscan=s.overscan!=0;
        ui.locked=locked;ui.raw=s.raw;ui.ocio=!s.path.empty();
        std::ostringstream status,meta,ev,gamma;
        ev<<std::setprecision(3)<<s.exposure;gamma<<std::setprecision(3)<<s.gamma;
        ui.exposure=ev.str();ui.gamma=gamma.str();
        if(!error.empty()){status<<error;ui.issue=true;}
        else if(!pickToken.empty()){
            status<<(pickStatus.empty()?"Pick RGB: click the current image   Esc: cancel":pickStatus.c_str());
            ui.issue=true; // The pending action instruction takes precedence over hover help.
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
        if(!ui.pin_status) meta<<int(s.zoom*100)<<"%   |   "<<(gpu?"Vulkan":"FP32");
        ui.status=status.str();ui.meta=meta.str();
        w.paint(pixels,"ReaMier Viewer",ui);
    }
};
std::unique_ptr<Session> session;
appearance::Theme theme=appearance::fallback;
}
bool active(){return bool(session);}
void set_theme(appearance::Theme new_theme){
    if(theme==new_theme)return;
    theme=new_theme;
    if(session){
        session->window.theme=theme;
        // A palette change is a chrome repaint, not a new Viewer frame.
        session->window.chromeDirty=true;
    }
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
void shutdown(){if(session) session->admission.invalidate();session.reset();}
void toggle(){
    if(session){session->forget();session->window.close=true;return;}
    auto v=std::make_unique<Session>();
    v->window.theme=theme;
    v->window.open();
    session=std::move(v);
}
void show(bool flip){
    if(!session)toggle();
    if(session->closing){session->reopen=true;session->reopenFlip=flip;return;}
    session->forget();
    session->window.close=false;
    session->flip=flip;
    session->dirty=true;
}
void tick(void* root,void* project,Snapshot snap,double seconds,RendererOptions options,bool locked,bool hidden,std::string request,std::string* response,bool playing,std::string overlay,std::string pick){
    const auto ticket=trace.tick();
    perf::Row point;point.ticket=ticket;point.playing=playing;
    const auto event=[&](perf::Event kind) noexcept {
        if(!ticket.id) return;
        point.event=kind;point.at=perf::ns();trace.append(point);
    };
    if(!session){event(perf::Event::viewer_closed);return;}
    auto& v=*session;auto& w=v.window;
    w.poll();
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
        if(!visible){v.coverage_context.reset();event(perf::Event::hidden);v.trace_scope(0);if(v.wanted.id)v.forget();v.dirty=true;return;}
        if(w.dirty && v.wanted.id)v.forget();
    }
#else
    if(hidden) w.close=true;
#endif
    if(w.close){
        v.coverage_context.reset();
        event(perf::Event::closing);
        v.trace_scope(1);
        if(!v.closing){v.forget();v.closing=true;}
        if(auto discarded=v.worker.try_take();discarded && discarded->trace.ticket.id) {
            discarded->trace.event=perf::Event::discarded_on_close;
            discarded->trace.at=perf::ns();trace.append(discarded->trace);
        }
        v.presenter.try_close();
        if(v.presenter.exited())v.worker.try_close(); // retire WSI before its renderer owner
        if(v.worker.exited()){
            const bool reopen=v.reopen,flip=v.reopenFlip;
            shutdown();
            if(reopen) show(flip);
        }
        return;
    }
    if(!root || !snap){
        v.coverage_context.reset();
        event(perf::Event::no_snapshot);
        v.trace_scope(2);
        v.set_source_status({});
        if(v.owner){v.owner=nullptr;v.b.reset();v.image.reset();v.shown.reset();}
        if(w.chromeDirty)v.paint();
        return;
    }
    if(w.w<=0 || w.h<=0 || size_t(w.w)*w.h>33554432 || !std::isfinite(seconds)){
        v.coverage_context.reset();
        if(v.wanted.id)v.forget();
        event(perf::Event::invalid);v.trace_scope(3);return;
    }
    const auto rate=snap->scene.frame_rate;
    const auto frame=std::llround(seconds*rate.to_double());
    const auto time=frame_time(frame,rate);
    const auto now=perf::ns();
    if(v.wanted.id && !playing && v.desiredTime!=time) v.forget();
    if(playing && v.playhead) {
        // REAPER provides clock position rather than a seek serial. Treat a
        // transport discontinuity larger than clock + frame jitter as new.
        const auto wall=double(perf::elapsed(v.playTick,now))/1e9;
        if(std::abs(seconds-*v.playhead)>std::max(.25,4*wall+2/rate.to_double())) v.forget();
    }
    v.trace_scope(locked?5:4);
    if(v.owner!=root){
        v.presented=-1;v.have_decode=false;v.have_gpu_decode=false;v.have_original_decode=false;v.have_playback_buffer=false;v.last_render_backend.clear();
        v.owner=root;v.b.reset();v.image.reset();v.freeze=false;v.settings={};
        v.projectPath.clear();v.projectDisplay.clear();v.projectView.clear();
        v.dirty=true;
    }
    if(v.projectPath!=snap->scene.ocio_config || v.projectDisplay!=snap->scene.ocio_display ||
       v.projectView!=snap->scene.ocio_view) {
        v.projectPath=v.settings.path=snap->scene.ocio_config;
        v.projectDisplay=v.settings.display=snap->scene.ocio_display;
        v.projectView=v.settings.view=snap->scene.ocio_view;
        v.settings.look.clear();v.settings.raw=false;++v.settings.colorRevision;
        v.dirty=true;
    }
    if(v.source!=project || options.backend!=v.currentBackend) {
        v.have_decode=false;
        v.have_gpu_decode=false;
        v.have_original_decode=false;v.have_playback_buffer=false;
    }
    if(v.source!=project || w.dirty || v.locked!=locked || options.backend!=v.currentBackend ||
       !v.desiredOptions || !same_options(options,*v.desiredOptions)){
        if(v.source!=project){v.image.reset();v.b.reset();v.shown.reset();v.freeze=false;v.chips={};v.error.clear();}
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
        v.shown==snap && v.image && v.stamp==frame_time(std::llround(seconds*snap->scene.frame_rate.to_double()),snap->scene.frame_rate);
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
    if(picking || !guide_edit(!request.empty(),locked,playing,settingsRef.roi || settingsRef.mode!=0))
        request.clear();
    if(v.guideRequest!=request) {
        v.guideRequest=request;
        v.dragging=false;
    }
    std::string token,stageId;
    double gx=0,gy=0;
    std::istringstream message(request);
    message.imbue(std::locale::classic());
    std::vector<std::pair<double,double>> coords;
    message>>token>>stageId;
    while(message>>std::ws && !message.eof()) {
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
            const auto rate=snap->scene.frame_rate;
            const auto at=frame_time(std::llround(seconds*rate.to_double()),rate);
            auto matrix=guideMatrix(*snap,at,stageId);
            if(!matrix) coords.clear();
            else { toLocal=*matrix; toCanvas=inverse(toLocal); }
        } catch(const std::invalid_argument&) { coords.clear(); }
    }
    auto projectHandles=[&] {
        Guide result;
        for(auto [x,y]:coords) {
            auto uv=map_handle(toCanvas,x,y,view.iw,view.ih);
            result.points.push_back(view.screen(uv.first,uv.second));
        }
        return result;
    };
    if(!picking && !(v.buttons&1) && (w.buttons&1)) {
        v.dragIndex=projectHandles().hit(w.mx,w.my);
        v.dragging=v.dragIndex>=0;
    }
    v.input(snap->scene.width,snap->scene.height,picking);
    view={w.w,w.h,snap->scene.width,snap->scene.height,settingsRef.zoom,settingsRef.panX,settingsRef.panY,settingsRef.overscan};
    if(settingsRef.roi || settingsRef.mode!=0) coords.clear();
    Guide next=projectHandles();
    if(!guide_slot(coords.size(),v.dragIndex)) v.dragging=false;
    if(v.dragging) {
        next.points[v.dragIndex]={w.mx,w.my};
        if(!(w.buttons&1)) {
            v.dragging=false;
            if(response && inside(0,w.w,w.mx) && inside(0,w.h,w.my)) {
                auto canvasPoint=view.normalized(w.mx,w.my);
                auto uv=map_handle(toLocal,canvasPoint.first,canvasPoint.second,view.iw,view.ih);
                std::ostringstream out;
                out.imbue(std::locale::classic());
                out<<token<<" "<<std::setprecision(17)<<uv.first<<" "<<uv.second<<" "<<v.dragIndex+1;
                *response=out.str();
            }
        }
    }
    if(next.points!=v.guide.points) v.dirty=true;
    v.guide=std::move(next);
    if(w.close){v.coverage_context.reset();v.forget();event(perf::Event::closing);return;}
    if(v.dirty){v.forget();v.dirty=false;v.shown.reset();v.error.clear();}
    if(playing){v.playhead=seconds;v.playTick=now;}
    point.frame=frame;point.generation=v.admission.epoch();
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
    if(!v.wanted.id || v.requested!=snap || v.desiredTime!=time) request_frame();
    // Invalidate synchronously before the next timeline read; there is no
    // wait for the worker with the previous target to finish.
    auto effective=v.settings;
    if(picking)effective.inspect=true;
    if(v.freeze){effective.inspect=true;effective.mode=0;}
    Target pane{w.platform,w.canvas,w.w,w.h,v.guide};
    if(v.coverage_enabled){
        Work scope{snap,time,options,pane,effective,v.b,v.wanted,{}};
        scope.root=root;scope.project=project;scope.locked=locked;
        const bool eligible=snap->error.empty() && !snap->pending && native_surface(snap,effective,options) &&
            Engine::wsi_cacheable(scope);
        v.coverage_context.update(scope,eligible);
    }
    using namespace reamier::host::source_loading;
    if(const auto loading=at(snap->viewer_sources,time,Clock::now())) {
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
    if(w.chromeDirty)v.paint(); // Chrome is independent of canvas pixels.
    auto observed=v.presenter.try_take();
    if(observed)v.presenting=false;
    else observed=v.worker.try_take();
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
            completed.frame_to_paint=!r.pixels.empty();
            std::optional<perf::Sample> painted;
            if(completed.ticket.id) painted.emplace();
            {perf::Scope paint_call(perf::Stage::native_paint_api,painted?&*painted:nullptr);v.paint(r.pixels);}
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
    if(requests::needs_renewal(v.wanted,v.lastAccepted,now)) request_frame();
    if(!v.presenting && !v.awaiting_present && v.submittedId!=v.wanted.id){
        auto row=v.desiredTrace;
        if(row.ticket.id) row.submitted=perf::ns();
        Work ordinary{snap,time,options,std::move(pane),std::move(effective),v.b,v.wanted,row};
        ordinary.root=root;ordinary.project=project;ordinary.locked=locked;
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
std::string native_history_coverage(void* project,double left,double right,int pixels,const char* known) {
    namespace coverage=native_coverage;
    if(!session || session->closing || session->window.close)return "closed";
    const auto& v=*session;
    if(!v.coverage_enabled || !v.coverage)return "off";
    const auto& key=v.coverage_context;
    if(!key.epoch || key.project!=project || !project || key.snapshot.expired() ||
       v.window.dirty || v.window.canvas!=key.canvas || v.window.w!=key.w || v.window.h!=key.h)
        return "unavailable";
    if(!std::isfinite(left) || !std::isfinite(right-left) || !(left<right) ||
       pixels<1 || pixels>coverage::max_width)return "unavailable";
    const auto live=v.coverage->read(key.epoch);
    if(!live || live->state==coverage::State::waiting)return "waiting";
    if(live->state!=coverage::State::ready)return "unavailable";
    const auto token=std::to_string(live->epoch)+":"+std::to_string(live->serial);
    if(known && token==known)return "same";
    std::string result="N1 "+token+" "+(live->ramPending?"copying":live->ramEnabled?"ready":"off")+"\n";
    auto tier=[&](const auto& frames,char discriminator) {
        std::optional<coverage::Span> pending;
        const auto output=[&] {
            result+=discriminator;
            result+='\t';result+=std::to_string(pending->a);
            result+='\t';result+=std::to_string(pending->b);result+='\n';
        };
        for(unsigned i=0;i<frames.count;++i){
            auto cell=coverage::project(frames.time[i],key.rate,left,right,pixels);
            if(!cell)continue;
            if(pending && cell->a<=pending->b)pending->b=std::max(pending->b,cell->b);
            else {if(pending)output();pending=cell;}
        }
        if(pending)output();
    };
    tier(live->gpu,'g');tier(live->ram,'r');
    return result;
}
void start_performance_capture(){trace.start();}
std::string save_performance_capture(const char* resource) {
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
