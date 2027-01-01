#include "cache_codec.hpp"
#include "comp_bake.hpp"
#include <chrono>
#include "preview_archive.hpp"
#include "preview_playback.hpp"
#include "runtime.hpp"
#include "static_spans.hpp"
#include "viewer_idle_reuse.hpp"
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace reamier;
using namespace reamier::host;
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
static void dependency_spans() {
    auto p=std::make_shared<PreparedProject>();
    auto& scene=p->scene;
    scene.width=16;scene.height=12;scene.frame_rate=30;
    Clip c;c.id=c.participant_id=c.take_id="card";c.kind=LayerKind::solid;
    c.rgb=0xf13214;c.range={0,1};
    VideoTrack back;back.id="background";back.clips={c};
    VideoTrack top;top.id="title";
    c.id=c.take_id=c.participant_id="logo";c.rgb=0x1180ee;c.range={Time(1,4),Time(3,4)};
    top.clips={c};scene.tracks={top,back};
    const auto end=[&](int i) {
        std::int64_t after;
        spans::Analysis(*p,i,60).inspect(after);
        return after;
    };
    check(end(0)==8 && end(8)==23 && end(23)==30,"Clip in/out is not half open on the frame grid");
    auto& logo=scene.tracks[0].clips[0];
    logo.fade_out=TimeRange{Time(1,2),Time(3,4)};
    check(end(8)==15 && end(15)==16,"Fade boundary reused a constant image");
    logo.fade_out.reset();
    logo.effects={Effect{"animate","reamier.brightness",true,{{"gain",1}}, {}}};
    p->automation={{"animate","gain",8,
        std::make_shared<const std::vector<double>>(std::vector<double>{1,1,1,.5,1,1})}};
    check(end(8)==11 && end(11)==12 && end(12)==14,"Skipped interior key or endpoint");
    p->automation.clear();
    logo.parent_keys.emplace(0,identity_affine);
    check(end(8)==9,"Inherited key accepted");logo.parent_keys.clear();
    logo.effects[0].service="reamier.echo";check(end(8)==9,"Temporal input accepted");
    logo.effects[0].service="third.party";check(end(8)==9,"Unresolved dependency accepted");
    logo.effects.clear();
    scene.tracks[0].folder="background";
    check(end(0)==8 && end(8)==23,"Folder dependencies missing");
    scene.tracks[0].folder.clear();
    scene.tracks[0].dissolves.push_back({"d","card","logo",{Time(1,3),Time(1,2)},{Time(1,3),Time(1,2)}});
    check(end(8)==10 && end(10)==11,"Dissolve timing omitted");
    scene.tracks[0].dissolves.clear();
    RendererOptions opt;opt.backend=RenderBackend::cpu;
    RenderWorker worker(opt);
    auto before=worker.render(p,0,30);
    auto held=worker.render(p,7./30,30);
    check(held.rgba==before.rgba && worker.diagnostics().static_prefix_hits==1,"Worker RAW hold failed");
    auto after=worker.render(p,8./30,30);
    check(after.rgba!=held.rgba,"Entered layer was skipped");
    check(worker.render(p,7./30,30).rgba==before.rgba,"New group leaked into a reverse seek before its start");
    auto edit=std::make_shared<PreparedProject>(*p);
    ++edit->revision;edit->scene.tracks[0].clips[0].rgb=0x123456;
    check(worker.render(edit,9./30,30).rgba!=after.rgba,"Edit kept prior working pixels");
    check(worker.render(p,9./30,30).rgba==after.rgba,"Undo restored wrong image");
    // The fading layer joins the constant group at frame 8. Its new
    // validity cannot inherit the earlier start of the background alone.
    auto fade=std::make_shared<PreparedProject>(*p);
    auto& moving=fade->scene.tracks[0].clips[0];
    moving.range={0,1};moving.fade_in=TimeRange{0,Time(8,30)};
    auto halfway=worker.render(fade,4./30,30);
    auto done=worker.render(fade,8./30,30);
    check(done.rgba!=halfway.rgba && worker.render(fade,4./30,30).rgba==halfway.rgba,
          "Growing RAW group reused a future image on reverse seek");
}
static void nested_boundaries() {
    host::PreparedProject p;auto& s=p.scene;
    s.width=s.height=16;s.frame_rate=30;
    Clip instance;instance.id=instance.participant_id="instance";
    instance.kind=LayerKind::composition;instance.source_id="inner";
    instance.composition_start=Time(1,10);instance.composition_length=1;instance.range={0,1};
    Clip child;child.id=child.participant_id="inside";child.owner="inner";
    child.kind=LayerKind::solid;child.range={Time(1,10),Time(9,20)};
    VideoTrack t;t.id="stack";t.clips={instance,child};s.tracks={t};
    std::int64_t after;
    host::spans::Analysis(p,0,30).inspect(after);
    check(after==11,"Fractional precomp edge was not projected back to the parent");
    auto& c=s.tracks[0].clips[0];c.reverse_composition=true;
    host::spans::Analysis(p,0,30).inspect(after);
    check(after==1,"Reverse instance shared a forward span");
    c.reverse_composition=false;
    c.effects={{"remap","reamier.time_remap",true,{{"source_time",.2}}, {}}};
    host::spans::Analysis(p,0,30).inspect(after);
    check(after==1,"Remap skipped a potential change in child time");
}
static void branch_edits() {
    auto snap=std::make_shared<PreparedProject>();
    Scene& s=snap->scene;
    s.width=32;s.height=24;s.frame_rate=30;
    auto solid=[](const std::string& id,unsigned rgb) {
        Clip c;c.id=c.take_id=c.participant_id=id;c.range={0,2};
        c.kind=LayerKind::solid;c.rgb=rgb;
        VideoTrack t;t.id=id+"-track";t.clips={c};return t;
    };
    s.tracks={solid("moving",0x12ef46),solid("base",0x476eba)};
    auto& top=s.tracks.front().clips.front();
    top.fade_in=TimeRange{0,1};
    RendererOptions opt;opt.backend=RenderBackend::cpu;
    RenderWorker worker(opt);
    auto initial=worker.render(snap,5./30,30);
    auto next=std::make_shared<PreparedProject>(*snap);
    ++next->revision;
    next->scene.tracks[0].clips[0].rgb=0xe67222;
    auto frame=worker.render(next,6./30,30);
    check(frame.rgba!=initial.rgba,"Foreground edit did not change output");
    check(worker.diagnostics().static_prefix_hits>0,"Independent RAW background lost after foreground edit");
    check(worker.render(snap,5./30,30).rgba==initial.rgba,"Undo changed the original pixels");
    auto changed=std::make_shared<PreparedProject>(*next);
    ++changed->revision;
    changed->scene.tracks[1].clips[0].rgb=0x660000;
    auto changedFrame=worker.render(changed,6./30,30);
    check(changedFrame.rgba!=frame.rgba,"Backdrop edit reused stale pixels");
    Renderer reference(opt);
    check(changedFrame.rgba==reference.render_frame(changed->scene,6).rgba,"Export differed from cold render");
    auto timeScene=std::make_shared<PreparedProject>(*snap);
    timeScene->scene.tracks[0].clips[0].effects={{"temporal","reamier.echo",true,{},{}}};
    const auto hits=worker.diagnostics().static_prefix_hits;
    worker.render(timeScene,4./30,30);
    worker.render(timeScene,5./30,30);
    check(worker.diagnostics().static_prefix_hits>hits,"Temporal foreground invalidated the background");
}
static void idle_edit_ranges() {
    PreparedProject p;
    Scene& s=p.scene;s.width=32;s.height=16;s.frame_rate=30;
    Clip a;a.id=a.take_id=a.participant_id="A";a.range={0,2};a.kind=LayerKind::solid;a.rgb=0x112233;
    Clip b=a;b.id=b.take_id=b.participant_id="B";b.range={Time(1,4),Time(3,4)};b.rgb=0xe02030;
    b.effects={{"gain","reamier.brightness",true,{{"gain",1}}, {}}};
    VideoTrack back,front;back.id="back";front.id="front";back.clips={a};front.clips={b};
    s.tracks={front,back};
    auto edit=p;
    ++edit.revision;
    edit.scene.tracks[0].clips[0].effects[0].parameters["gain"]=.45;
    const auto fx=rv::idle::compare(p,edit);
    check(fx.keep(0,8) && fx.keep(23,60),"An edit outside the alias discarded its entire history");
    check(!fx.keep(8,9) && !fx.keep(22,23) && !fx.keep(0,60),"Edit overlapping an alias went undetected");
    check(!fx.keep(-1,3) && !fx.keep(23,23) && !fx.keep(32,31),"Invalid alias accepted");
    check(rv::idle::compare(edit,p).dirty==fx.dirty,"Undo invalidated different frames");
    RendererOptions opt;opt.backend=RenderBackend::cpu;
    Renderer cold(opt);
    for(int i:{0,7,8,22,23,40}) {
        const auto x=cold.render_frame(p.scene,i).rgba,y=cold.render_frame(edit.scene,i).rgba;
        check((x==y)==fx.keep(i,i+1),"Reused interval disagreed with cold composition");
    }
    edit=p;edit.scene.tracks[0].clips[0].range={1,Time(5,4)};
    const auto moved=rv::idle::compare(p,edit);
    check(!moved.keep(8,9) && moved.keep(23,30) && !moved.keep(30,38) && moved.keep(38,60),
          "Moving an item failed to invalidate both old and new ranges");
    edit=p;edit.scene.tracks[0].opacity=.5;
    auto tr=rv::idle::compare(p,edit);
    check(tr.keep(23,60) && !tr.keep(9,10),"Track edit escaped its active frame range");
    edit=p;edit.scene.tracks[0].clips.clear();
    auto removed=rv::idle::compare(p,edit);
    check(removed.keep(0,8) && !removed.keep(9,10),"Removed item still displayed");
    edit=p;edit.scene.working[""]={4,2};
    check(!rv::idle::compare(p,edit).keep(0,1),"Working profile revision reused prior pixels");
    edit=p;edit.scene.tracks[0].clips[0].effects[0].service="reamier.echo";
    check(!rv::idle::compare(p,edit).keep(0,1),"An unbounded temporal input crossed a revision");
    edit=p;edit.scene.tracks[0].clips[0].parent="A";
    check(!rv::idle::compare(p,edit).keep(23,60),"Unverified parenting dependency admitted");
    edit=p;edit.automation={{"gain","gain",9,std::make_shared<const std::vector<double>>(1,.1)}};
    edit.scene.automation_key="changed";
    const auto keyed=rv::idle::compare(p,edit);
    check(!keyed.keep(9,10) && keyed.keep(23,60),"Edited clip automation escaped its support");
    auto equal=edit;
    equal.automation[0].values=std::make_shared<const std::vector<double>>(1,.1);
    check(rv::idle::compare(edit,equal).keep(0,60),"Identical automation lost retained pixels");
    equal.automation[0].values=std::make_shared<const std::vector<double>>(1,.2);
    check(!rv::idle::compare(edit,equal).keep(9,10),"Matching automation key hid a changed sample");
    edit=p;edit.scene.tracks[0].enabled=false;
    check(!rv::idle::compare(p,edit).keep(8,9) && rv::idle::compare(p,edit).keep(23,60),
          "Muted foreground didn't invalidate exactly its visible range");
    edit=p;edit.scene.tracks[0].solo=true;
    check(!rv::idle::compare(p,edit).keep(23,60),"Solo track hid a longer background without invalidation");
    edit=p;std::swap(edit.scene.tracks[0],edit.scene.tracks[1]);
    check(!rv::idle::compare(p,edit).keep(8,9),"Layer reorder changed the composite");
    s.media.emplace_back();auto& asset=s.media.front();
    asset.id="source";asset.path="media";asset.width=32;asset.height=16;
    auto& video=s.tracks[0].clips[0];video.kind=LayerKind::media;video.source_id=asset.id;
    edit=p;edit.scene.tracks[0].clips[0].mapping.rate=Time(2);
    check(!rv::idle::compare(p,edit).keep(8,9) && rv::idle::compare(p,edit).keep(0,8),
          "Retime failed to invalidate the visible video range");
    edit=p;edit.scene.media[0].original_rotation=1;
    check(!rv::idle::compare(p,edit).keep(10,11),"Media definition changed without invalidation");
}
static void bridge_playback() {
    double fps=30000./1001;
    const auto at=[&](int n){return (n+30)/fps-.001;};
    const auto empty=[](double){return false;};
    using bridge_preview::slots;
    check(slots(true,0,1024)==1 && slots(true,64,0)==1 && slots(true,64,511)==1 &&
          slots(true,64,512)==2 && slots(true,64,1023)==2 && slots(false,64,1024)==2 &&
          slots(true,64,1024)==4,"Bridge forecast exceeded its hot-cache share");
    bridge_preview::Window w;
    check(w.observe(at(0),fps,2,2,empty) && !w.count,"Bridge predicted on startup");
    check(!w.observe(at(0),fps,2,2,empty) && !w.count,"A poll started playback");
    for(int i=1;i<=3000;++i) {
        check(!w.observe(at(i),fps,2,2,empty) && w.count==2 &&
              w.contains(w.key(at(i+1))) && w.contains(w.key(at(i+2))) &&
              !w.contains(w.key(at(i+3))),"Bridge forecast drift or unbounded prediction");
    }
    check(w.observe(at(0),fps,2,2,empty) && !w.count,"Loop retained a future frame");
    check(!w.observe(at(1),fps,2,1,empty) && w.count==1,"Delivery-only Bridge forecast overflow");
    check(w.observe(at(2),fps,4,2,empty) && !w.count,"Changed clock retained forecast");
    check(w.observe(at(3),24,4,2,empty) && !w.count,"Changed rate retained forecast");
    for(unsigned capacity:{1u,2u,4u}){
        // Rendering the next picture costs two requests: predicting only
        // one step ahead forever would miss every single frame.
        bridge_preview::Window slow;
        slow.observe(at(0),fps,2,capacity,empty);
        slow.observe(at(1),fps,2,capacity,empty);
        auto start=slow.steps;
        slow.observe(at(2),fps,2,capacity,empty);
        slow.observe(at(3),fps,2,capacity,empty);
        slow.completed(start);
        slow.retarget(slow.count,empty);
        auto rendering=[&](double t){return t==slow.key(at(6));};
        check(slow.lead==3 && rendering(slow.next[0]),"Repeatedly predicted a late frame");
        for(int n:{4,5}) {
            slow.observe(at(n),fps,2,capacity,rendering);
            check(slow.count==capacity && rendering(slow.next[0]),
                  "Discarded a reachable frame or exceeded the number of slots");
        }
        check(slow.observe(at(0),fps,2,capacity,rendering) && !slow.count && slow.lead==1,
              "Seek kept old forecasts or a stale render duration");
    }

    bridge_preview::Window fast;
    fast.observe(at(0),fps,2,4,empty);
    fast.observe(at(1),fps,2,4,empty);
    fast.completed(0);
    fast.retarget(4,empty);
    check(fast.count==4 && fast.lead==2 && !fast.contains(fast.key(at(2))),
          "Fast forecast ignored its lead");
    for(unsigned i=0;i<4;++i)
        check(fast.next[i]==fast.key(at(3+i)),"Missing or duplicate fast forecast");
    fast.lead=8;
    fast.retarget(4,empty);
    check(fast.count==1 && fast.next[0]==fast.key(at(9)),"Exceeded eight-frame limit");

    auto project=std::make_shared<PreparedProject>();
    project->scene.width=8;project->scene.height=8;
    project->scene.frame_rate={30000,1001};
    auto playback=std::make_shared<PreviewPlayback>();
    project->playback=playback;
    playback->publish({1,1});
    RendererOptions cfg;
    cfg.preview_bytes=4096;
    auto quota=cfg.preview_quota=std::make_shared<preview_ram::Quota>();
    quota->configure(cfg.preview_bytes,false);
    quota->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    RenderWorker worker(cfg);
    int owner;
    worker.publish(&owner,project);
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(8);
    const auto pause=[&](){
        check(std::chrono::steady_clock::now()<until,"Bridge forecast timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    };
    const auto request=[&](int n,std::uint64_t token) {
        // A live callback can skip a contended lock. Only retry a skipped
        // observation; a cache miss must remain a miss in this test.
        const auto before=worker.diagnostics();
        for(;;){
            auto result=worker.preview_now(&owner,project,at(n),fps,token);
            const auto after=worker.diagnostics();
            if(after.preview_fallbacks!=before.preview_fallbacks ||
               after.preview_hits!=before.preview_hits)return result;
            pause();
        }
    };
    std::shared_ptr<const PreparedProject> snapshot;
    while(!worker.try_snapshot(&owner,snapshot))pause();
    check(snapshot==project,"Wrong nonblocking snapshot");
    check(!request(0,2),"Cold bridge returned a picture");
    while(!worker.take_refresh())pause();
    auto held=request(0,2);
    check(held && !request(1,2),"Live playback substituted an older picture");
    while(worker.preview_size()!=3*256)pause();
    check(!worker.take_refresh(),"Speculation requested a host refresh");
    // Shrink the hot cache to two frames. Touching 2 makes frame 3
    // older by LRU, yet it must survive the insertion of frame 4.
    quota->configure(4*256,false);
    check(bool(request(2,2)),"Missing first prediction after cache resize");
    while(worker.preview_size()!=2*256)pause();
    quota->configure(cfg.preview_bytes,false);
    check(request(3,2) && request(4,2),"Evicted a needed prediction before a burst");
    check(!request(0,2),"Seek reused a frame from a previous epoch");
    while(!worker.take_refresh())pause();
    playback->publish({-1,1});
    check(!worker.preview_now(&owner,project,at(0),fps,2) && !request(0,4),
          "Stale clock accepted the previous frame");
    fps=60;
    check(!request(0,4),"Frame survived a change in request rate");
    while(!worker.take_refresh())pause();
    check(!request(1,4),"No forecast was expected before the second observation");
    // One callback should fill the whole window, with only one pending job.
    while(worker.preview_size()!=5*256)pause();
    check(!worker.take_refresh(),"Forecast triggered a host refresh");
    for(int n=2;n<=5;++n)check(bool(request(n,4)),"Missing high-rate burst frame");
    worker.forget(&owner);
    while(!worker.try_snapshot(&owner,snapshot))pause();
    check(!snapshot && held->rgba.size()==256,"Closing project invalidated an owned image");
    while(quota->used(preview_ram::Tier::history)!=256)pause();
    held.reset();
    check(!quota->used(preview_ram::Tier::history),"Bridge quota survived its final lease");
}
int main() {
    try {
        bridge_playback();
        idle_edit_ranges();
        nested_boundaries();
        branch_edits();
        dependency_spans();
        {
            CompBake b;
            b.folder=std::filesystem::temp_directory_path()/("rm-bake-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            check(std::filesystem::create_directory(b.folder),"test directory");
            Clip c; c.composition_length=b.length=Time(1);
            Frame f; f.width=3; f.height=1; f.rgba={128,0,0,128,0,0,0,0,0,255,0,255};
            b.width=2; b.height=1; b.scale=2; b.master=true;
            b.write(0,shrink_bake(f,2));
            int w=0,h=0;
            check(b.read(c,{},true,w,h)==std::vector<std::uint8_t>({255,0,0,64,0,255,0,255}),"odd edge and alpha");
            check(b.read(c,{},false,w,h).empty(),"export must bypass half resolution");
            b.scale=1; b.width=3;
            check(b.read(c,{},true,w,h).empty(),"mismatched dimensions");
            b.write(0,f);
            check(b.read(c,{},false,w,h).size()==12,"full proxy for export");
            check(b.read(c,Time(1,50),false,w,h).empty(),"subframe export uses live source");
            check(b.read(c,Time(1,25),true,w,h).empty(),"missing frame");
            std::filesystem::resize_file(b.path(0),3);
            check(b.read(c,{},true,w,h).empty(),"damaged file");
            f.width=b.width=128; f.height=b.height=128;
            f.rgba.resize(128*128*4);
            std::uint32_t noise=1;
            for(auto& v:f.rgba){noise=noise*1664525u+1013904223u; v=std::uint8_t(noise>>24);}
            b.write(0,f);
            f.rgba[128]^=1;
            b.write(1,f);
            check(std::filesystem::file_size(b.path(1))<4096 && b.load(1)==f.rgba,"lossless temporal dictionary");
            b.write(12,f);
            std::filesystem::resize_file(b.path(0),3);
            check(b.load(1).empty() && b.load(12)==f.rgba,"damaged reference stops at keyframe");
#ifdef REAMIER_PROXY_EXR
            b.width=2; b.height=1;
            for(int d:{3,4}) {
                b.depth=d; b.space=4;
                std::vector<float> hdr{-2.f,2.f,d==3?0.75f:1.00000036f,.5f,4.f,0.f,1.f,1.f};
                b.write_float(0,hdr,2,1);
                check(b.load_float(0)==hdr,"HDR values must survive an EXR round trip");
                auto reader=float_reader({{"child",b}},false);
                c.source_id="child";
                check(reader(c,{},w,h)==hdr && w==2 && h==1,"master EXR read");
                check(reader(c,Time(1,50),w,h).empty(),"EXR master rejects off-grid time");
                std::fstream io(b.exr_path(0),std::ios::in|std::ios::out|std::ios::binary);
                io.seekg(-1,std::ios::end);
                char tail=0; io.get(tail);
                io.seekp(-1,std::ios::end); io.put(char(tail^1)); io.close();
                check(b.load_float(0).empty(),"payload corruption must be a cache miss");
                b.write_float(0,hdr,2,1);
                b.space=2;
                check(b.load_float(0).empty(),"wrong primaries");
                b.space=4;
                std::filesystem::resize_file(b.exr_path(0),3);
                check(b.load_float(0).empty(),"truncated EXR");
            }
#endif
            std::filesystem::remove_all(b.folder);
        }
        SampledParameter envelope{"opacity", "value", -1,
            std::make_shared<const std::vector<double>>(std::initializer_list<double>{0., .5, 1.})};
        check(envelope.sample(-.5) == .25 && envelope.sample(.25) == .625 &&
              envelope.sample(1) == 1 && !envelope.sample(1.1), "Subframe interpolation or endpoint failed");
        RenderWorker worker;
        {
            PreviewArchive cache;
            Bytes bits(65536*2); for(std::size_t i=0;i<bits.size();++i) bits[i]=static_cast<std::uint8_t>((i/2)>>(8*(i%2)));
            auto packed=pack_cache(bits,nullptr,8); Bytes unpacked(bits.size());
            check(unpack_cache(unpacked,packed.data(),packed.size(),nullptr,8) && bits==unpacked,"FP16 shuffle roundtrip");
            Frame solid{64,64,std::vector<std::uint8_t>(16384,42)};
            cache.reset(1,512,0,true);
            cache.store(1.0,solid);
            check(cache.used()>0 && cache.used()<512,"LZ4 did not compress constant image");
            check(cache.load(1,1.0)->rgba==solid.rgba && !cache.load(2,1.0),"archive revision mismatch");
            cache.reset(1,0,48,true); cache.store(7,solid);
            auto disk=cache.load(1,7); check(disk && disk->rgba==solid.rgba,"Zstd disk cache");
            cache.reset(2,0,32768,false);
            cache.store(1,solid); cache.store(2,solid); cache.store(3,solid);
            check(!cache.load(2,1) && cache.load(2,3)->rgba==solid.rgba,"disk ring eviction failed");
            cache.reset(3,0,0,false);
            check(!cache.load(3,3),"archive persisted across revisions");
        }
        int project_identity = 0;
        auto first = std::make_shared<PreparedProject>();
        first->scene.width = 8; first->scene.height = 8;
        first->scene.frame_rate = {30000,1001}; first->revision = 1;
        const auto preview=[&](RenderWorker& live,int frame,std::weak_ptr<const Frame>& previous){
            live.preview_now(&project_identity,first,frame);
            const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(4);
            while(!live.take_refresh()){
                check(std::chrono::steady_clock::now()<until,"Bridge preview timed out");
                std::this_thread::yield();
            }
            check(live.preview_size()==256,"Bridge must retain one hot 8x8 image");
            // Refresh announces the new hot frame before the optional spill.
            // A queued request can preempt that spill. The worker releases
            // the evicted frame after storing it, so wait without pinning it.
            while(!previous.expired()){
                check(std::chrono::steady_clock::now()<until,"Bridge eviction timed out");
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            previous=live.preview_now(&project_identity,first,frame);
            check(!previous.expired(),"Bridge did not publish the requested hot frame");
        };
        // The native Viewer owns a quarter of the shared disk cap. Check
        // the last hit and first overwrite through the real Bridge ring.
        for(bool checkpoints:{false,true})for(int excess:{0,1}) {
            RendererOptions cfg;
            cfg.preview_bytes=0;cfg.disk_bytes=1024;cfg.compress_preview=false;
            if(checkpoints)cfg.checkpoint_directory=(std::filesystem::temp_directory_path()/"reamier-feedback").u8string();
            RenderWorker live(cfg);
            live.publish(&project_identity,first);
            const int disk_frames=checkpoints?1:3;
            std::weak_ptr<const Frame> previous;
            for(int i=0;i<=disk_frames+excess;++i)preview(live,i,previous);
            preview(live,0,previous);
            check(live.diagnostics().archive_hits==std::uint64_t(!excess),"Bridge disk share overflow or premature eviction");
        }
        {
            RendererOptions cfg;
            cfg.preview_bytes=768;cfg.compress_preview=false;
            auto q=cfg.preview_quota=std::make_shared<preview_ram::Quota>();
            q->configure(cfg.preview_bytes,false);
            q->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
            RenderWorker live(cfg);
            live.publish(&project_identity,first);
            std::weak_ptr<const Frame> previous;
            preview(live,0,previous);preview(live,1,previous);
            live.render(first,0,30); // Wait for the last frame destructor on the worker.
            const auto history=[&]{return q->used(preview_ram::Tier::history);};
            check(history()==512,"Bridge did not retain one hot and one cold image");
            cfg.preview_bytes=0;q->configure(0,false);
            live.configure(cfg);
            const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
            while(history() && std::chrono::steady_clock::now()<until)std::this_thread::yield();
            check(!history(),"Disabled idle Bridge archive held Viewer RAM");
        }
        {
            std::promise<void> entered, resume;
            auto gate=resume.get_future().share();
            std::atomic<int> calls{0};
            RendererOptions cfg;
            cfg.preview_bytes=256;
            cfg.preview_divisor=4;
            RenderWorker live(cfg,[&]{
                if(++calls==1){ entered.set_value(); gate.wait(); }
            });
            live.publish(&project_identity,first);
            auto lookup=[&](int n){ return live.preview_now(&project_identity,first,n/30.); };
            auto cold=lookup(0);
            auto started=entered.get_future().wait_for(std::chrono::seconds(3));
            auto seek=std::async(std::launch::async,[&]{lookup(1);return lookup(2);});
            bool ready=seek.wait_for(std::chrono::seconds(1))==std::future_status::ready;
            resume.set_value();
            check(!cold && started==std::future_status::ready && ready && !seek.get(),"preview waited on blocked renderer");
            auto until=std::chrono::steady_clock::now()+std::chrono::seconds(4);
            while(!live.take_refresh() && std::chrono::steady_clock::now()<until) std::this_thread::yield();
            auto latest=lookup(2);
            check(latest && latest->width==2 && calls==2,"scrub request not coalesced");
            check(live.diagnostics().cancelled_jobs>=1,"obsolete preview must stop before rendering");
            check(live.preview_size()<=256,"RAM cache overflow");
            check(live.diagnostics().preview_hits==1 && live.diagnostics().preview_drops==1,"preview coalescing metrics");
            check(live.render(first,0,30,true).width==8,"preview scale reached export");
            live.publish(&project_identity,std::make_shared<PreparedProject>(*first));
            check(!lookup(2) && live.preview_size()==0 && latest->width==2,"stale result or invalid lease");
        }
        auto with_comp=[&] {
            auto state=std::make_shared<PreparedProject>(*first);
            Clip c;
            c.kind=LayerKind::composition;
            c.id=c.take_id=c.participant_id="inst";
            c.source_id="nested";
            c.range={0,1};
            VideoTrack tr;
            tr.id="video";
            tr.clips.push_back(c);
            state->scene.tracks.push_back(tr);
            return state;
        };
        {
            // Playback has advanced while the first decode is in progress.
            // Keep the nearby prior result without claiming an exact refresh.
            auto state=with_comp();
            std::promise<void> entered[2],resume[2];
            int calls=0;
            state->preview_bake=[&](const Clip&,Time,int& w,int& h) {
                const int i=calls++;
                if(i<2) {
                    entered[i].set_value();
                    resume[i].get_future().wait_for(std::chrono::seconds(6));
                }
                w=h=1;
                return std::vector<std::uint8_t>{255,0,0,255};
            };
            RenderWorker live;
            live.publish(&project_identity,state);
            auto lookup=[&](int n){return live.preview_now(&project_identity,state,n/30.);};
            lookup(0);
            auto one=entered[0].get_future().wait_for(std::chrono::seconds(4));
            lookup(1);
            resume[0].set_value();
            auto two=entered[1].get_future().wait_for(std::chrono::seconds(4));
            auto last=lookup(2);
            bool refresh=live.take_refresh();
            resume[1].set_value();
            check(one==std::future_status::ready && two==one,"missing playback requests");
            check(last && last->rgba.at(0)==255 && !refresh,"continuous playback discarded every completed frame");
        }
        for(bool fail:{false,true}) {
            auto state=with_comp();
            std::promise<void> entered,resume;
            std::atomic<int> calls{0};
            state->export_bake=[&](const Clip&,Time,int& w,int& h) {
                if(++calls==1) {
                    entered.set_value();
                    resume.get_future().wait_for(std::chrono::seconds(6));
                }
                if(fail) throw std::runtime_error("broken proxy");
                w=h=1;
                return std::vector<std::uint8_t>{255,0,0,255};
            };
            RenderWorker output;
            auto request=[&] {
                try { return output.render(state,.011,30,true).rgba.at(0)==255 && !fail; }
                catch(const std::exception& e) { return fail && std::string(e.what()).find("broken proxy")!=std::string::npos; }
            };
            auto a=std::async(std::launch::async,request);
            auto active=entered.get_future().wait_for(std::chrono::seconds(4));
            auto b=std::async(std::launch::async,request);
            const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
            while(!output.diagnostics().joined && std::chrono::steady_clock::now()<until)
                std::this_thread::yield();
            resume.set_value();
            bool ok=a.get() && b.get();
            check(active==std::future_status::ready && ok && calls==1,"export must share work, pixels and failures");
            check(request() && calls==2,"completed export must not mask a retry");
        }
        worker.publish(&project_identity, first);
        auto acquired = worker.snapshot(&project_identity);
        auto second = std::make_shared<PreparedProject>(*first);
        second->scene.width = 16; second->revision = 2;
        worker.publish(&project_identity, second);
        const auto retained = worker.render(acquired, frame_time(10, first->scene.frame_rate).to_double(), first->scene.frame_rate.to_double());
        check(retained.width == 8 && acquired->revision == 1, "Captured pixels and revision must refer to the same immutable scene");
        auto queued = std::async(std::launch::async, [&] {
            return worker.render(worker.snapshot(&project_identity), 0, second->scene.frame_rate.to_double());
        });
        check(queued.get().width == 16, "New render must use the newly acquired scene");
        for (auto state : {MediaState::preparing, MediaState::failed}) {
            auto mixed = std::make_shared<PreparedProject>(*first);
            MediaAsset unavailable;
            unavailable.id = "broken";
            unavailable.state = state;
            mixed->scene.media.push_back(unavailable);
            VideoTrack track;
            track.id = "track";
            Clip clip;
            clip.id = clip.take_id = clip.participant_id = clip.source_id = "broken";
            clip.range = {0, 1};
            track.clips.push_back(clip);
            mixed->scene.tracks.push_back(track);
            if (state == MediaState::failed) mixed->media_errors["broken"] = "Explicit FFmpeg selection failed";
            mixed->isolate_unavailable_media();
            if (state == MediaState::failed)
                check(mixed->export_error == "Explicit FFmpeg selection failed", "Preserve backend diagnostics verbatim");
            check(!mixed->ready() && mixed->pending == (state == MediaState::preparing) &&
                  mixed->export_error.empty() == mixed->pending, "Export must distinguish pending and failed video");
            bool refused = false;
            try { worker.render(mixed, 0, 30, true); } catch (const std::runtime_error&) { refused = true; }
            check(refused, "Offline render silently omitted unavailable video");
            check(worker.render(mixed, 0, first->scene.frame_rate.to_double()).rgba == retained.rgba,
                  "An unavailable item must leave preview transparent");
        }
        worker.forget(&project_identity);
        check(!worker.snapshot(&project_identity), "Closed project must no longer be discoverable");
        check(worker.render(acquired, 0, first->scene.frame_rate.to_double()).width == 8,
              "An acquired immutable render survives removal of the project lookup");
        bool failed = false;
        try { worker.render(&project_identity, 0, 30); } catch (const std::exception&) { failed = true; }
        check(failed, "A new request for a closed project must fail");
        check(worker.diagnostics().cpu_frames == 5 && worker.diagnostics().gpu_frames == 0,
              "Completed render diagnostics must be visible when its future completes");
        auto subframe = std::make_shared<PreparedProject>(*first);
        subframe->automation.push_back(envelope);
        check(worker.render(subframe, .011, 60, true).rgba == retained.rgba,
              "Different render FPS or off-grid timestamp rejected");
        auto settings=worker.configuration();
        settings.disk_bytes=0;
        for(bool automatic:{false,true,false}) {
            settings.auto_viewer_disk=automatic;
            worker.configure(settings);
            check(worker.configuration().auto_viewer_disk==automatic,
                  "Viewer Auto and disabled both have zero shared bytes, but must switch live");
        }
        settings.viewer_cache_parent="other";
        worker.configure(settings);
        check(worker.configuration().viewer_cache_parent=="other","Folder-only edit lost");
        settings.viewer_disk_bytes=2ULL<<30;
        worker.configure(settings);
        check(worker.configuration().viewer_disk_bytes==2ULL<<30,"Viewer-only limit change lost");
        worker.configure({RenderBackend::automatic, false});
        check(worker.configuration().backend == RenderBackend::automatic, "Backend configuration was not stored");
        check(worker.render(acquired, 0, first->scene.frame_rate.to_double()).width == 8,
              "A backend change must preserve the captured project and frame dimensions");
        check(worker.diagnostics().requested_backend == RenderBackend::automatic,
              "The newly configured backend was not used by the next job");
        worker.configure({RenderBackend::cpu, false});
        check(worker.render(acquired, 0, first->scene.frame_rate.to_double()).rgba == retained.rgba,
              "Returning to CPU changed the captured transparent frame");
        const double fps=first->scene.frame_rate.to_double();
        worker.render(first,0,fps,true);
        auto next=worker.render(first,1.0/fps,fps,true);
        check(next.width==8 && worker.diagnostics().ahead_hits==1,"offline prediction not reused");
        check(worker.render(second,2.0/fps,fps,true).width==16,"stale snapshot reused");
        check(worker.diagnostics().ahead_hits==1,"stale prediction counted");
        for(int i=3;i<20;++i) {
            auto at=frame_time(i,second->scene.frame_rate).to_double();
            check(worker.render(second,at,fps,true).width==16,"wrong output during sequential export");
        }
        check(worker.diagnostics().ahead_hits==18,"queued request discarded a matching prediction");
        worker.reset_renderer();
        worker.render(second,frame_time(20,second->scene.frame_rate).to_double(),fps,true);
        check(worker.diagnostics().ahead_hits==18,"old settings reused after reset");
        std::cout << "Runtime snapshot lifetime and generation checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
