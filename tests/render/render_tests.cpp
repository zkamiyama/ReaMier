
#ifdef REAMIER_EXR
#include <OpenEXR/ImfRgbaFile.h>
#endif
#include "reamier/renderer.hpp"
#include "reamier/static_preview.hpp"
#include "reamier/raw_inputs.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace reamier;
using Color = std::array<int, 4>;

namespace {
int checks = 0;
void require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void pixel(const Frame& frame, int x, int y, Color expected, const std::string& label, int tolerance = 0) {
    const auto offset = (static_cast<std::size_t>(y) * frame.width + x) * 4;
    for (std::size_t channel = 0; channel < 4; ++channel)
        require(std::abs(static_cast<int>(frame.rgba[offset + channel]) - expected[channel]) <= tolerance,
                label + " pixel channel " + std::to_string(channel) + " expected " + std::to_string(expected[channel])
                + " got " + std::to_string(frame.rgba[offset + channel]));
}

void solid(const Frame& frame, Color expected, const std::string& label, int tolerance = 0) {
    for (int y = 0; y < frame.height; ++y)
        for (int x = 0; x < frame.width; ++x) pixel(frame, x, y, expected, label, tolerance);
}

Scene scene_for(const std::filesystem::path& root) {
    Scene scene;
    scene.width = scene.height = 16;
    scene.frame_rate = Rational(25);
    for (const auto* name : {"red", "blue", "white", "half-white", "clear", "sequence", "landscape", "mutable", "broken", "ntsc", "still"}) {
        MediaAsset asset;
        asset.id = name; asset.path = (root / (std::string(name) + ".mkv")).string();
        asset.width = 16; asset.height = std::string(name) == "landscape" ? 8 : 16;
        asset.frame_rate = Rational(25);
        asset.logical_extent = TimeRange{0, std::string(name) == "sequence" ? Time(6, 25) : Time(1)};
        if (std::string(name) == "ntsc") {
            asset.frame_rate = Rational(30000, 1001);
            asset.logical_extent = TimeRange{0, Time(8 * 1001, 30000)};
        }
        if (std::string(name) == "still") {
            asset.is_still_image = true;
            asset.logical_extent = TimeRange{0, Time(1, 25)};
        }
        scene.media.push_back(asset);
    }
    VideoTrack track;
    track.id = "front";
    scene.tracks.push_back(track);
    return scene;
}

Clip clip(const std::string& id, const std::string& source, Time start = 0, Time end = 1, std::int64_t order = 0) {
    Clip value;
    value.id = id; value.take_id = id + "-take"; value.participant_id = id + "-participant";
    value.source_id = source; value.range = {start, end}; value.stack_order = order;
    return value;
}

Effect effect(const std::string& id, const std::string& service, std::map<std::string, double> parameters) {
    Effect value;
    value.id = id; value.service = service; value.parameters = std::move(parameters);
    return value;
}

void expect_error(Renderer& renderer, const Scene& scene, RenderErrorCode code, const std::string& label) {
    try { renderer.render(scene, 0); }
    catch (const RenderError& error) { require(error.code() == code, label + " wrong error code: " + error.what()); return; }
    throw std::runtime_error(label + " unexpectedly rendered a frame");
}

void merge_tests(Renderer& renderer) {
    Scene s;
    s.width=s.height=16;
    s.frame_rate=25;
    VideoTrack front,back;
    front.id="front";
    back.id="back";
    auto a=clip("A",""),b=clip("B","");
    a.kind=b.kind=LayerKind::solid;
    a.stack_order=1;
    a.rgb=0xcc3300;
    b.rgb=0x3366ff;
    front.clips={a};
    back.clips={b};
    s.tracks={front,back};
    auto check=[&](Merge mode,Color rgba) {
        s.tracks[0].clips[0].merge=mode;
        solid(renderer.render(s,0),rgba,merge_name(mode),1);
    };
    require(a.merge==Merge::over && !parse_merge("wrong-mode"),"invalid or missing merge mode");
    check(Merge::over,{204,51,0,255});
    check(Merge::under,{51,102,255,255});
    check(Merge::plus,{255,153,255,255});
    check(Merge::minus,{153,0,0,255});
    check(Merge::from,{0,51,255,255});
    check(Merge::difference,{153,51,255,255});
    check(Merge::screen,{214,133,255,255});
    check(Merge::multiply,{41,20,0,255});
    check(Merge::min,{51,51,0,255});
    check(Merge::max,{204,102,255,255});
    check(Merge::average,{128,77,128,255});
    check(Merge::divide,{255,128,0,255});
    check(Merge::exclusion,{173,112,255,255});
    check(Merge::geometric,{82,68,0,255});
    check(Merge::hard_light,{173,41,0,255});
    check(Merge::overlay,{82,41,255,255});
    check(Merge::soft_light,{90,78,255,255});
    check(Merge::color_burn,{0,0,255,255});
    check(Merge::color_dodge,{255,128,255,255});
    check(Merge::hypot,{210,114,255,255});
    check(Merge::xor_,{0,0,0,0});
    s.tracks[0].opacity=.5; // Fused track opacity must retain its terminal merge.
    check(Merge::multiply,{46,61,128,255});
    check(Merge::mask,{26,51,128,128});
    check(Merge::stencil,{26,51,128,128});
    check(Merge::matte,{77,64,128,255});
    check(Merge::copy,{102,26,0,128});
    s.tracks[1].opacity=.5;
    check(Merge::conjoint_over,{102,26,0,128});
    check(Merge::disjoint_over,{128,77,128,255});
    check(Merge::atop,{64,38,64,128});
    check(Merge::out,{51,13,0,64});
    s.tracks={front};
    check(Merge::in,{0,0,0,0}); // A single clip still has a transparent backdrop.
    s.tracks[0].clips.push_back(b);
    check(Merge::multiply,{41,20,0,255});
    check(Merge::from,{0,51,255,255});
    check(Merge::over,{204,51,0,255});
}

void static_prefix_tests() {
    Scene scene;
    scene.width=scene.height=16;
    scene.working[""]={4,2};
    auto layer=[](std::string id,unsigned rgb) {
        auto c=clip(id,"generated");
        c.kind=LayerKind::solid;c.rgb=rgb;
        VideoTrack t;t.id=id+"-track";t.clips={c};return t;
    };
    scene.tracks={layer("moving",0x2678be),layer("middle",0xba3c11),layer("base",0xffd3b2)};
    scene.tracks[0].clips[0].fade_in=TimeRange{0,1};
    scene.tracks[1].opacity=.173;
    scene.tracks[2].effects={effect("hdr","reamier.brightness",{{"gain",4}})};
    auto key=[] {return std::make_shared<const static_preview::Prefix>(static_preview::Prefix{0,8,2});};
    scene.static_prefix=key();
    RendererOptions options;
    auto quota=options.preview_quota=std::make_shared<preview_ram::Quota>();
    quota->configure(preview_ram::MiB,false);
    Renderer cached(options),reference;
    const auto scratch=[&]{return quota->used(preview_ram::Tier::scratch);};
    const auto compare=[&](Time t,std::uint64_t hits) {
        auto cold=scene;
        cold.static_prefix.reset();
        std::vector<float> raw,expected;
        cold.capture=[&](std::vector<float> p){expected=std::move(p);};
        auto hot=scene;
        hot.capture=[&](std::vector<float> p){raw=std::move(p);};
        reference.render(cold,t);
        cached.render(hot,t);
        require(raw.size()==16*16*4 && raw.size()==expected.size() && raw[0]>1 &&
                !std::memcmp(raw.data(),expected.data(),raw.size()*sizeof(float)),
                "Static group changed working-space FP32 pixels");
        require(cached.diagnostics().static_prefix_hits==hits,"Incorrect static track reuse");
    };
    compare(0,0);
    compare(Time(7,25),1);
    compare(Time(2,25),2); // reverse seek
    require(scratch()==16*16*4*sizeof(float),"Expected one charged working-space group");
    compare(Time(8,25),2);
    require(!scratch(),"Expired static group retained scratch");
    compare(0,2);
    compare(Time(1,50),2); // off grid
    scene.tracks.erase(scene.tracks.begin());
    scene.static_prefix=key();
    compare(0,2);
    compare(Time(1,25),3); // entire stack
    scene.tracks[1].clips[0].rgb=0xefa4d9;
    scene.static_prefix=key();
    compare(0,3);
    cached.clear_cache();
    require(!scratch(),"clear_cache retained the static group");
    scene.capture=[](std::vector<float>){throw RenderError(RenderErrorCode::cancelled,"capture cancelled");};
    expect_error(cached,scene,RenderErrorCode::cancelled,"Cancelled prefix capture");
    require(!scratch(),"Cancelled capture published a static group");
    scene.capture={};
    compare(0,3);
    quota->observe([]{return preview_ram::HostRam{8*preview_ram::GiB,preview_ram::MiB};});
    compare(Time(1,25),3);
    require(!scratch(),"Memory pressure retained the static group");
}


void raw_graph_tests() {
    // Compare every working channel (including HDR and hidden alpha) and the
    // final export for the same request. A new snapshot simulates an edit.
    RendererOptions options;
    options.tile_rows=4;
    auto quota=options.preview_quota=std::make_shared<preview_ram::Quota>();
    quota->configure(16*preview_ram::MiB,false);
    Renderer warm(options),cold;
    Scene scene;
    scene.width=24;scene.height=32;scene.frame_rate=30;
    scene.working[""]={4,2};
    const auto solid_track=[](const std::string& name,unsigned rgb) {
        auto c=clip(name,""); c.kind=LayerKind::solid;c.rgb=rgb;
        VideoTrack t;t.id=name+"-track";t.clips={c};return t;
    };
    bool hdr=false;
    const auto compare=[&](int frame) {
        scene.snapshot=std::make_shared<const int>(frame);
        auto ref=scene;
        scene.raw_graph=std::make_shared<raw::Graph>();
        ref.raw_graph.reset();
        std::vector<float> actual,expected;
        ref.capture=[&](auto p){expected=std::move(p);};
        scene.capture=[&](auto p){actual=std::move(p);};
        cold.render_frame(ref,frame);
        warm.render_frame(scene,frame);
        scene.capture={};ref.capture={};
        require(expected.size()==std::size_t(scene.width)*scene.height*4 && expected.size()==actual.size() &&
                !std::memcmp(actual.data(),expected.data(),actual.size()*sizeof(float)),
                "RAW dependency cache changed working pixels");
        hdr=std::any_of(actual.begin(),actual.end(),[](float channel){return channel>1.f;});
        const auto d=warm.diagnostics();
        require(cold.render_frame(ref,frame).rgba==warm.render_frame(scene,frame).rgba,
                "RAW dependency cache changed export");
        return d;
    };
    auto back=solid_track("back",0xfe3510),front=solid_track("logo",0x60a052);
    back.effects={effect("bright","reamier.brightness",{{"gain",3.6}})};
    auto moving=solid_track("moving",0x2e2333);
    moving.clips[0].fade_in=TimeRange{0,1};
    VideoTrack folder;folder.id="folder";folder.opacity=.32;
    front.folder=folder.id;
    scene.tracks={folder,front,moving,back};
    const auto scratch=[&] {return quota->used(preview_ram::Tier::scratch);};
    compare(1);
    require(scratch()>=2*24*32*4*sizeof(float),"Static background and foreground cannot coexist");
    auto d=warm.diagnostics();
    require(compare(6).raw_group_hits>=d.raw_group_hits+2,"Expected two independent cached groups");
    require(hdr,"Lost HDR highlights on RAW reuse");
    scene.tracks[1].clips[0].merge=Merge::in;
    compare(6); // A merge change invalidates the accumulated group.
    scene.tracks[1].clips[0].merge=Merge::over;
    scene.tracks[1].clips[0].rgb=0xff00dd;
    d=warm.diagnostics();
    require(compare(9).raw_group_hits>d.raw_group_hits,"Logo edit invalidated unrelated background");
    scene.tracks[1]=front;
    compare(2); // Undo and reverse seek
    warm.clear_cache();
    require(!scratch(),"Clearing the graph left a working image charged");

    moving.clips[0].effects={
        effect("adjust","reamier.brightness",{{"gain",2}}),
        effect("blur","reamier.gaussian_blur",{{"radius",3},{"sigma",1.5}}),
        effect("pan","reamier.transform",{{"translate_x",1}})};
    scene.tracks={moving,back};
    compare(3);
    d=warm.diagnostics();
    scene.tracks[0].clips[0].effects.back().parameters["translate_x"]=4;
    require(compare(5).raw_stage_hits>d.raw_stage_hits,"Animated transform recomputed the static FX prefix");
    scene.tracks[0].clips[0].effects[0].parameters["gain"]=1.34;
    compare(5);

    // A transform edit without active animation also preserves the preceding
    // blur, even if the earlier request could cache the entire root fold.
    scene.tracks[0].clips[0].fade_in.reset();
    warm.clear_cache();
    compare(6);
    d=warm.diagnostics();
    scene.tracks[0].clips[0].effects.back().parameters["translate_x"]=-2;
    require(compare(6).raw_stage_hits>d.raw_stage_hits,"Discarded the static blur beneath an edited transform");

    auto nested=solid_track("nest",0);
    auto& instance=nested.clips[0];
    instance.kind=LayerKind::composition;instance.source_id="child";instance.fade_in=TimeRange{0,1};
    auto member=back;member.clips[0].owner="child";member.effects.clear();
    scene.tracks={nested,member};
    warm.clear_cache();
    compare(4);
    d=warm.diagnostics();
    require(compare(6).raw_group_hits>d.raw_group_hits,"Static child was not reused across parent instants");
    scene.tracks[1].clips[0].rgb=0x111122;
    compare(6);

    moving.clips[0].effects.back()=effect("hold","reamier.frame_hold",{{"frame",2},{"mix",.78}});
    scene.tracks={moving,back};
    warm.clear_cache();
    compare(1);
    d=warm.diagnostics();
    const auto reused=compare(7);
    require(reused.raw_stage_hits>d.raw_stage_hits && reused.raw_group_hits>d.raw_group_hits,
            "Temporal FX prevented upstream and background reuse");

    auto& chain=scene.tracks[0].clips[0].effects;
    chain.erase(chain.begin(),chain.begin()+2);
    warm.clear_cache();
    compare(7);
    d=warm.diagnostics();
    require(compare(1).raw_stage_hits>d.raw_stage_hits,"Unfiltered temporal source recomputed");
    scene.tracks[0].clips[0].rgb=0xe00103;
    compare(7);
    scene.available_bytes=24*32*4*sizeof(float);
    compare(8);
    require(scratch()<=scene.available_bytes,"Evicted RAW input retained or exceeds the available budget");
    scene.available_bytes=UINT64_MAX;

    auto cursor=solid_track("cursor",0x7bee00);
    cursor.clips[0].effects={effect("offset","reamier.transform",{{"translate_y",17}})};
    scene.tracks={cursor,back};
    warm.clear_cache();
    compare(0);
    d=warm.diagnostics();
    scene.tracks[0].clips[0].effects[0].parameters["translate_y"]=19;
    require(compare(1).raw_tile_hits>d.raw_tile_hits,"No clean output strips were reused");
    for(int depth=1;depth<=4;++depth) {
        scene.working[""]={depth,2};
        scene.tracks[0].clips[0].effects[0].parameters["translate_y"]=-13;
        compare(2);
        scene.tracks[0].clips[0].effects[0].parameters["translate_y"]=-13.75;
        compare(2);
    }
    scene.tracks[0].clips[0].effects[0].parameters["translate_y"]=32.25;
    compare(3);
    scene.tracks[1].clips[0].rgb=0x0000ff;
    compare(3);
    scene.available_bytes=0;
    compare(3);
    require(!scratch(),"Memory pressure pinned RAW cache");
    scene.available_bytes=UINT64_MAX;
    scene.capture=[](auto){throw RenderError(RenderErrorCode::cancelled,"Cancelled consumer");};
    expect_error(warm,scene,RenderErrorCode::cancelled,"Cancelled graph capture");
    require(!scratch(),"Published RAW nodes from cancelled capture");
    scene.capture={};
    compare(0);
    quota->configure(0,false);
    compare(1);
    require(!scratch(),"Disabled RAW cache kept a working image");
}

void source_decode_diagnostics_tests(const std::filesystem::path& root) {
    Renderer renderer; // Explicit API default is CPU; Vulkan can also call MLT.
    auto scene=scene_for(root);
    auto synthetic=clip("solid","",0,1);
    synthetic.kind=LayerKind::solid;
    scene.tracks[0].clips={synthetic};
    renderer.render(scene,0);
    require(renderer.diagnostics().cpu_decode_frames==0,"generated frame is not an MLT source decode");

    scene.tracks[0].clips={clip("clip","sequence")};
    renderer.render_frame(scene,0);
    const auto reads=renderer.diagnostics().cpu_decode_frames;
    require(reads==1,"one new validated source frame read");
    renderer.render_frame(scene,0);
    require(renderer.diagnostics().cpu_decode_frames==reads,"a reused source sample is not another read");
    renderer.render_frame(scene,2);
    require(renderer.diagnostics().cpu_decode_frames==reads+1,"new source frame increments the counter");

    scene.tracks[0].clips[0].source_id="broken";
    expect_error(renderer,scene,RenderErrorCode::decode_failed,"broken media is not a successful read");
    require(renderer.diagnostics().cpu_decode_frames==reads+1,"decode failure does not increment valid-source count");
}

void time_and_decode_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    solid(renderer.render(scene, 0), {0, 0, 0, 0}, "empty scene");
    {
        auto layer=clip("shape","generated:shape");
        layer.kind=LayerKind::graphics;
        auto art=scene;
        art.tracks.front().clips={layer};
        solid(renderer.render(art,0),{0,0,0,0},"graphics starts transparent");
        art.tracks.front().clips.front().effects={effect("poly","reamier.shape_fill",{
            {"center_x",.5},{"center_y",.5},{"width",.75},{"height",.75},{"sides",5},
            {"color_r",1},{"color_g",0},{"color_b",0}})};
        auto result=renderer.render(art,0);
        pixel(result,8,8,{255,0,0,255},"shape interior");
        pixel(result,0,0,{0,0,0,0},"shape exterior");
    }
    {
        auto capture=scene;
        capture.working[""]={4,2};
        bool received=false;
        capture.capture=[&](std::vector<float> p){received=p.size()==std::size_t(scene.width)*scene.height*4;};
        require(renderer.render(capture,0).rgba.empty() && received,"working output bypasses SDR frame");
    }
    {
        auto multi=scene;
        multi.working[""]={4,2};
        for(int i=0;i<4;++i) {
            auto c=clip("parallel-"+std::to_string(i),i%2?"red":"blue",0,1,i);
            c.opacity=.4;
            c.effects={effect("bright-"+std::to_string(i),"reamier.brightness",{{"gain",1.25}})};
            multi.tracks.front().clips.push_back(c);
        }
        RendererOptions cfg;
        cfg.workers=3;
        Renderer parallel(cfg);
        cfg.workers=0;
        Renderer serial(cfg);
        auto expected=serial.render(multi,0).rgba;
        require(parallel.render(multi,0).rgba==expected,"parallel layer order");
        require(parallel.diagnostics().scheduled>=4 && !serial.diagnostics().scheduled,"live graph scheduling");
        cfg.workers=3;
        cfg.parallel_bytes=1;
        Renderer limited(cfg);
        require(limited.render(multi,0).rgba==expected && !limited.diagnostics().scheduled,
                "no speculative allocations under RAM pressure");
        std::promise<void> reached,release;
        auto gate=release.get_future().share();
        multi.capture=[&](std::vector<float> p) {
            reached.set_value();
            gate.wait();
            require(!p.empty(),"working pixels");
        };
        auto held=std::async(std::launch::async,[&]{parallel.render(multi,0);});
        bool started=reached.get_future().wait_for(std::chrono::seconds(5))==std::future_status::ready;
        auto other=std::async(std::launch::async,[&]{return serial.render(scene,0);});
        bool concurrent=other.wait_for(std::chrono::seconds(3))==std::future_status::ready;
        release.set_value();
        held.get(); other.get();
        require(started && concurrent,"working output callback held the MLT factory lock");
        multi.capture={};
        multi.cancelled=[] {return true;};
        expect_error(parallel,multi,RenderErrorCode::cancelled,"obsolete render");
        multi.cancelled={};
        require(parallel.render(multi,0).rgba==expected,"new generation after cancellation");
    }
    {
        auto longRun=scene;
        longRun.width=longRun.height=2;
        auto c=clip("long","generated",0,720);
        c.kind=LayerKind::solid; c.rgb=0xFF0000;
        c.effects={effect("long-trail","reamier.feedback",{{"decay",.75}})};
        longRun.tracks[0].clips={c};
        RendererOptions cfg; cfg.workers=0;
        solid(Renderer(cfg).render_frame(longRun,17000),{255,0,0,255},"terminal replay leaves do not exhaust graph fuel");
    }
    {
        auto mixed=scene;
        auto c=clip("mixed","red",0,1);
        c.effects={effect("shift","reamier.transform",{{"translate_x",1}}),
                   effect("gain","reamier.brightness",{{"gain",.5}})};
        mixed.tracks[0].clips={c};
        RendererOptions cfg; cfg.workers=0;
        const auto reference=Renderer(cfg).render(mixed,0);
        Renderer concurrent;
        require(concurrent.render(mixed,0).rgba==reference.rgba && concurrent.diagnostics().scheduled>0,
                "parallel prefix must stop immediately before the MLT filter");
    }
    auto sequence = clip("sequence-clip", "sequence", 0, Time(6, 25));
    scene.tracks[0].clips = {sequence};
    solid(renderer.render_frame(scene, 0), {255, 0, 0, 255}, "first source frame");
    {
        auto temporal=scene;
        auto& fx=temporal.tracks[0].clips[0].effects;
        fx={effect("difference","reamier.frame_difference",{})};
        solid(renderer.render_frame(temporal,2),{0,255,255,255},"temporal direct seek");
        solid(renderer.render_frame(temporal,0),{0,0,0,255},"temporal first frame");
        solid(renderer.render_frame(temporal,1),{255,255,0,255},"temporal reverse seek");
        fx={effect("hold","reamier.frame_hold",{{"frame",1}}),
            effect("difference","reamier.frame_difference",{})};
        solid(renderer.render_frame(temporal,2),{0,0,0,255},"time effect replays upstream hold");
        fx.back().properties["upstream"]="@input";
        solid(renderer.render_frame(temporal,1),{255,255,0,255},"explicit temporal input bypasses hold");
        fx.pop_back();
        solid(renderer.render_frame(temporal,0),{0,255,0,255},"hold can read future");
        fx={effect("average","reamier.accumulation",{{"samples",2}})};
        solid(renderer.render_frame(temporal,2),{85,85,85,255},"three-frame average",1);
    }
    {
        auto history=scene;
        history.tracks[0].clips[0].effects={effect("trail","reamier.feedback",{{"decay",.5}})};
        solid(renderer.render_frame(history,2),{64,64,128,255},"feedback direct seek",1);
        solid(renderer.render_frame(history,1),{128,128,0,255},"feedback reverse seek",1);
        solid(renderer.render_frame(history,0),{255,0,0,255},"feedback seed");
        solid(renderer.render_frame(history,2),{64,64,128,255},"feedback repeat",1);
        history.snapshot=std::make_shared<int>(1);
        solid(renderer.render_frame(history,1),{128,128,0,255},"checkpoint",1);
        solid(renderer.render_frame(history,2),{64,64,128,255},"resume",1);
        {
            auto replay=history;
            replay.tracks[0].clips[0].effects.insert(replay.tracks[0].clips[0].effects.begin(),
                effect("before","reamier.transform",{{"translate_x",1}}));
            RendererOptions cfg;
            cfg.checkpoint_directory=(root/"feedback").u8string();
            cfg.disk_bytes=65536;
            cfg.workers=3;
            auto direct=cfg;
            direct.workers=0; direct.disk_bytes=0;
            auto reference=Renderer(direct).render_frame(replay,5);
            {
                Renderer first(cfg);
                first.render_frame(replay,3);
                require(first.diagnostics().feedback_jobs>=2,"feedback inputs must overlap");
                require(first.diagnostics().checkpoint_writes>0,"save replay state");
            }
            replay.snapshot=std::make_shared<int>(3);
            Renderer reopened(cfg);
            require(reopened.render_frame(replay,5).rgba==reference.rgba &&
                    reopened.diagnostics().checkpoint_hits>0,"resume across renderer instances");
            replay.preview_history=true;
            Renderer preview(cfg);
            require(preview.render_frame(replay,5).rgba==reference.rgba && !preview.diagnostics().checkpoint_hits,
                    "preview and export cannot share history");
            replay.preview_history=false;
            for(const auto& f:std::filesystem::directory_iterator(root/"feedback"))
                if(f.is_regular_file()) std::filesystem::resize_file(f.path(),7);
            Renderer damaged(cfg);
            require(damaged.render_frame(replay,5).rgba==reference.rgba && !damaged.diagnostics().checkpoint_hits,
                    "corrupt checkpoint must replay");
            replay.tracks[0].clips[0].effects.back().parameters["decay"]=1.;
            replay.snapshot=std::make_shared<int>(4);
            Renderer edited(cfg);
            pixel(edited.render_frame(replay,5),5,5,{255,0,0,255},"no stale checkpoint after edit");
            require(!edited.diagnostics().checkpoint_hits,"decay belongs to checkpoint key");
        }
        history.tracks[0].clips[0].effects[0].parameters["decay"]=1.;
        history.snapshot=std::make_shared<int>(2);
        solid(renderer.render_frame(history,3),{255,0,0,255},"invalidate after edit",1);
        history.preview_history=true;
        history.tracks[0].clips[0].effects[0].parameters["decay"]=.5;
        solid(renderer.render_frame(history,2),{64,64,128,255},"preview history",1);
        history.preview_history=false;
        history.tracks[0].clips[0].effects[0].parameters["decay"]=1.;
        solid(renderer.render_frame(history,3),{255,0,0,255},"isolate export history",1);
        renderer.render(scene,0);
    }
    const auto builds=renderer.diagnostics().cpu_tractor_builds;
    solid(renderer.render(scene, Time(1, 50)), {255, 0, 0, 255}, "subframe preceding-frame hold");
    solid(renderer.render_frame(scene, 2), {0, 0, 255, 255}, "nonsequential seek");
    solid(renderer.render_frame(scene, 1), {0, 255, 0, 255}, "backward seek");
    require(builds>0 && renderer.diagnostics().cpu_tractor_builds==builds,"warm seeks reuse the CPU tractor");
    scene.tracks[0].clips[0].effects={effect("remap","reamier.time_remap",{{"source_time",0}})};
    scene.animation=[](const auto&,const auto&,Time t) { return t < Time(2,25) ? .08 : .04; };
    solid(renderer.render_frame(scene,0),{0,0,255,255},"remap before decode");
    solid(renderer.render_frame(scene,1),{0,0,255,255},"remap freeze");
    solid(renderer.render_frame(scene,2),{0,255,0,255},"remap reverse");
    scene.animation={}; scene.tracks[0].clips[0].effects.clear();
    scene.frame_rate = Rational(50);
    solid(renderer.render_frame(scene, 1), {255, 0, 0, 255}, "output fps change preserves source rate");
    solid(renderer.render_frame(scene, 2), {0, 255, 0, 255}, "output fps change preserves source time");
    scene.frame_rate = Rational(25);
    solid(renderer.render(scene, Time(6, 25)), {0, 0, 0, 0}, "half-open clip end");
    scene.tracks[0].clips[0].mapping.source_origin = Time(1, 25);
    scene.tracks[0].clips[0].mapping.rate = Rational(2);
    solid(renderer.render(scene, Time(1, 25)), {255, 255, 0, 255}, "source offset and speed");
    scene.tracks[0].clips[0].mapping.source_origin = Time(5, 25);
    scene.tracks[0].clips[0].mapping.rate = Rational(-1);
    solid(renderer.render(scene, Time(1, 25)), {255, 0, 255, 255}, "reverse constant mapping");
    scene.tracks[0].clips[0].mapping.source_origin = Time(0);
    scene.tracks[0].clips[0].mapping.rate = Rational(1);
    scene.tracks[0].clips[0].mapping.loop_range = TimeRange{0, Time(6, 25)};
    scene.tracks[0].clips[0].range.end = Time(1);
    solid(renderer.render(scene, Time(7, 25)), {0, 255, 0, 255}, "loop uses original source interval");
    scene.tracks[0].clips[0].mapping.loop_range.reset();
    // A projected curved and looped native take must render the same images
    // at the current output frame grid before the first user edit.
    auto projected = scene;
    auto& projected_clip = projected.tracks[0].clips[0];
    projected_clip.mapping.markers = {{0,0,.7},{Time(2,25),Time(3,25),0},
                                      {Time(8,25),Time(7,25),0}};
    projected_clip.mapping.loop_range=TimeRange{0,Time(6,25)};
    const auto projected_keys=project_time_remap(projected_clip,projected.frame_rate);
    auto native=projected;
    projected_clip.effects={effect("projection","reamier.time_remap",{{"source_time",0}})};
    projected.animation=[&](const auto&,const auto&,Time t)->std::optional<double>{
        const auto key=std::find_if(projected_keys.begin(),projected_keys.end(),
                                    [&](const auto& point){return point.timeline==t;});
        require(key!=projected_keys.end(),"loop projection omitted render frame");
        return key->source.to_double();
    };
    for (std::int64_t i=0;i<25;++i)
        require(renderer.render_frame(native,i).rgba==renderer.render_frame(projected,i).rgba,
                "projected native timing changed decoded pixels");

    auto& asset = scene.media[5];
    asset.normalization_start = Time(2);
    asset.logical_extent = TimeRange{Time(2), Time(2) + Time(6, 25)};
    scene.tracks[0].clips[0].mapping.source_origin = Time(2) + Time(1, 25);
    scene.tracks[0].clips[0].mapping.rate = Rational(1);
    solid(renderer.render(scene, 0), {0, 255, 0, 255}, "normalization offset");
    asset.logical_extent = TimeRange{Time(2), Time(2) + Time(1, 10)};
    solid(renderer.render(scene, Time(3, 50)), {0, 0, 0, 0}, "CFR padding excluded at logical end");
    auto ntsc = scene_for(root);
    ntsc.frame_rate = Rational(30000, 1001);
    ntsc.tracks[0].clips = {clip("ntsc-clip", "ntsc")};
    const std::array<Color, 8> colors{{{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255},
        {255, 255, 0, 255}, {255, 0, 255, 255}, {0, 255, 255, 255}, {255, 0, 0, 255}, {0, 255, 0, 255}}};
    for (std::size_t index = 0; index < colors.size(); ++index)
        solid(renderer.render_frame(ntsc, static_cast<std::int64_t>(index)), colors[index], "exact NTSC frame index");
    ntsc.frame_rate = Rational(60000, 1001);
    solid(renderer.render_frame(ntsc, 4), {0, 0, 255, 255}, "exact fractional mixed output frame rate");
}

void leading_hold_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    auto& asset = scene.media[5]; // Six distinct decoded frames.
    asset.normalization_start = Time(1, 2);
    asset.logical_extent = TimeRange{Time(1, 2), Time(1, 2) + Time(6, 25)};
    scene.tracks[0].clips = {clip("delayed-video", "sequence")};
    solid(renderer.render(scene, 0), {0, 0, 0, 0}, "leading hold is opt-in");
    asset.hold_first_frame_before_start = true;
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "native leading hold starts at source zero");
    solid(renderer.render(scene, Time(499, 1000)), {255, 0, 0, 255}, "native leading hold before first PTS");
    solid(renderer.render(scene, Time(1, 2)), {255, 0, 0, 255}, "first PTS boundary keeps frame zero");
    solid(renderer.render(scene, Time(1, 2) + Time(1, 25)), {0, 255, 0, 255},
          "leading hold does not shift later frame times");
    scene.tracks[0].clips[0].mapping.source_origin = Time(-1, 1000);
    solid(renderer.render(scene, 0), {0, 0, 0, 0}, "negative original source time remains transparent");
    scene.tracks[0].clips[0].mapping.source_origin = Time(0);
    solid(renderer.render(scene, asset.logical_extent->end), {0, 0, 0, 0},
          "leading hold does not extend the logical video end");
}

void trailing_hold_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    auto& asset = scene.media[5]; // Last stored frame is cyan.
    asset.normalization_start = Time(1, 2);
    asset.logical_extent = TimeRange{Time(1, 2), Time(1, 2) + Time(6, 25)};
    asset.normalized_frame_count = 6;
    scene.tracks[0].clips = {clip("video-with-audio-tail", "sequence")};
    solid(renderer.render(scene, asset.logical_extent->end), {0, 0, 0, 0}, "trailing hold is opt-in");
    asset.hold_first_frame_before_start = true;
    asset.hold_last_frame_until = Time(9, 10);
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "trailing hold preserves the leading hold");
    solid(renderer.render(scene, Time(1, 2) + Time(1, 25)), {0, 255, 0, 255},
          "trailing hold does not shift presentation frame times");
    solid(renderer.render(scene, asset.logical_extent->end), {0, 255, 255, 255},
          "trailing hold starts at the exact logical video end");
    solid(renderer.render(scene, Time(899, 1000)), {0, 255, 255, 255},
          "trailing hold uses the final stored frame until the original source end");
    solid(renderer.render(scene, Time(9, 10)), {0, 0, 0, 0}, "original source end is exclusive");
    solid(renderer.render(scene, Time(19, 20)), {0, 0, 0, 0}, "source time after finite hold remains transparent");
    scene.tracks[0].clips[0].mapping.source_origin = Time(-1, 1000);
    solid(renderer.render(scene, 0), {0, 0, 0, 0}, "both holds leave negative source time transparent");
    scene.tracks[0].clips[0].mapping.source_origin = 0;
    asset.normalized_frame_count = 0;
    expect_error(renderer, scene, RenderErrorCode::invalid_scene,
                 "finite trailing hold requires an explicit stored frame count");
}

void composition_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    auto red = clip("red-clip", "red", 0, 1, 1);
    auto blue = clip("blue-clip", "blue", 0, 1, 2);
    blue.opacity = 0.5;
    scene.tracks[0].clips = {blue, red};
    solid(renderer.render(scene, 0), {128, 0, 128, 255}, "stack order and source-over");
    std::reverse(scene.tracks[0].clips.begin(), scene.tracks[0].clips.end());
    solid(renderer.render(scene, 0), {128, 0, 128, 255}, "stable stack order independent of container order");
    auto white_a = clip("white-a", "white", 0, Time(4, 25), 1);
    auto white_b = clip("white-b", "white", Time(2, 25), Time(6, 25), 2);
    scene.tracks[0].clips = {white_a, white_b};
    reconcile_automatic_dissolves(scene.tracks[0]);
    require(scene.tracks[0].dissolves.size() == 1, "ordinary overlap creates dissolve");
    solid(renderer.render(scene, Time(3, 25)), {255, 255, 255, 255}, "white dissolve does not create alpha hole");
    scene.tracks[0].clips[0].source_id = "half-white";
    scene.tracks[0].clips[1].source_id = "blue";
    solid(renderer.render(scene, Time(3, 25)), {64, 64, 192, 192}, "premultiplied alpha dissolve");
    VideoTrack background;
    background.id = "background";
    background.clips = {red};
    scene.tracks.push_back(background);
    solid(renderer.render(scene, Time(3, 25)), {128, 64, 192, 255}, "dissolve composed once over background");
    scene.tracks[0].clips.push_back(clip("transparent-third", "clear", 0, 1, 99));
    solid(renderer.render(scene, Time(3, 25)), {128, 64, 192, 255}, "transparent third preserves existing dissolve");
    auto split_scene = scene;
    const auto split = split_clip(scene.tracks[0].clips[0], Time(1, 10), {"right", "right-take", {}});
    split_scene.tracks[0].clips[0] = split.left;
    split_scene.tracks[0].clips.push_back(split.right);
    for (const auto time : {Time(2, 25), Time(1, 10), Time(3, 25), Time(7, 50), Time(4, 25)})
        require(renderer.render(split_scene, time).rgba == renderer.render(scene, time).rgba,
                "pure split keeps rendered transition phase");
    scene.tracks[0].enabled = false;
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "disabled front track");
    scene.tracks[0].enabled = true;
    scene.tracks[1].solo = true;
    solid(renderer.render(scene, Time(3, 25)), {255, 0, 0, 255}, "Video solo controls Video layers");
}

void still_image_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    scene.media.back().hold_last_frame_until = Time(1, 2);
    scene.media.back().normalized_frame_count = 1;
    scene.tracks[0].clips = {clip("still-clip", "still", Time(1), Time(4))};
    auto& image = scene.tracks[0].clips[0];
    image.mapping.source_origin = Time(99);
    image.mapping.rate = Rational(3);
    solid(renderer.render(scene, Time(2)), {128, 0, 0, 128},
          "real normalized PNG alpha remains visible beyond one second and ignores video offsets");
    solid(renderer.render(scene, Time(399, 100)), {128, 0, 0, 128}, "still holds until the Clip end");
    solid(renderer.render(scene, Time(4)), {0, 0, 0, 0}, "still obeys the half-open Clip range");
    image.fade_in = TimeRange{Time(1), Time(3)};
    solid(renderer.render(scene, Time(2)), {64, 0, 0, 64}, "still fades use project time");
    scene.media.back().is_still_image = false;
    image.mapping.source_origin = Time(0);
    image.mapping.rate = Rational(1);
    solid(renderer.render(scene, Time(2)), {0, 0, 0, 0},
          "one-frame video retains its finite logical extent");
}

void effect_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    auto red = clip("red", "red");
#ifdef REAMIER_TEST_OPENFX
    RendererOptions opt;
    opt.tile_rows=5;
    Renderer tiled("",opt);
    const auto catalog=tiled.openfx_filters();
    const std::string service="openfx.org.reamier.Green";
    require(std::find(catalog.begin(),catalog.end(),service)!=catalog.end(),"discover fixture OFX bundle");
    red.effects={effect("fixture",service,{})};
    scene.tracks[0].clips={red};
    solid(tiled.render(scene,0),{0,255,0,255},"OpenFX renders green over red");
    solid(tiled.render(scene,0),{0,255,0,255},"cached OpenFX renders green over red");
    auto seq=clip("previous","sequence",0,Time(6,25));
    seq.effects=red.effects;
    scene.tracks[0].clips={seq};
    solid(tiled.render_frame(scene,2),{0,255,0,255},"OFX previous green on blue");
    solid(tiled.render_frame(scene,1),{255,0,0,255},"OFX previous red after backward seek");
    solid(tiled.render_frame(scene,0),{0,255,0,255},"OFX resets temporal request at beginning");
    scene.tracks[0].clips[0].effects.insert(scene.tracks[0].clips[0].effects.begin(),effect("before","reamier.brightness",{{"gain",.5}}));
    solid(tiled.render_frame(scene,1),{128,0,0,255},"previous frame includes upstream brightness",1);
    scene.tracks[0].clips[0].effects.insert(scene.tracks[0].clips[0].effects.begin(),effect("previous2",service,{}));
    solid(tiled.render_frame(scene,2),{128,0,0,255},"two temporal filters recurse across frames",1);
    scene.tracks[0].clips[0].effects={effect("offset","reamier.transform",{{"translate_y",5}})};
    const auto expected_strip=renderer.render_frame(scene,0);
    scene.tracks[0].clips[0].effects.push_back(effect("fixture",service,{}));
    require(tiled.render_frame(scene,1).rgba==expected_strip.rgba,"OFX strips preserve vertical origin and partial last row");
#endif
    red.effects = {effect("brightness", "reamier.brightness", {{"gain", 0.5}}),
                   effect("opacity", "reamier.opacity", {{"value", 0.5}})};
    scene.tracks[0].clips = {red};
    solid(renderer.render(scene, 0), {64, 0, 0, 128}, "brightness preserves alpha and opacity premultiplies once");
    scene.tracks[0].clips[0].effects = {effect("move", "reamier.transform", {{"translate_x", 1}})};
    const auto moved = renderer.render(scene, 0);
    pixel(moved, 0, 8, {0, 0, 0, 0}, "translation gap");
    pixel(moved, 1, 8, {255, 0, 0, 255}, "translation source");
    scene.tracks[0].clips[0].effects.clear();
    scene.tracks[0].clips[0].fade_in = TimeRange{0, Time(1, 5)};
    solid(renderer.render(scene, Time(1, 10)), {128, 0, 0, 128}, "explicit fade phase");
    auto fade_split = split_clip(scene.tracks[0].clips[0], Time(1, 10), {"fade-right", "fade-right-take", {}});
    scene.tracks[0].clips = {fade_split.left, fade_split.right};
    solid(renderer.render(scene, Time(3, 20)), {191, 0, 0, 191}, "split inherits fade phase");
    scene.tracks[0].clips = {red};
    scene.tracks[0].clips[0].effects.clear();
    scene.tracks[0].clips[0].source_id = "landscape";
    auto fit = renderer.render(scene, 0);
    pixel(fit, 8, 3, {0, 0, 0, 0}, "contain upper gap");
    pixel(fit, 8, 4, {255, 0, 0, 255}, "contain picture starts");
    pixel(fit, 8, 11, {255, 0, 0, 255}, "contain picture ends");
    pixel(fit, 8, 12, {0, 0, 0, 0}, "contain lower gap");
    scene.tracks[0].clips[0].fit = FitMode::cover;
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "cover has no gap");
    scene.tracks[0].effects = {effect("missing","openfx.ReaMier.Nonexistent",{})};
    expect_error(renderer,scene,RenderErrorCode::unsupported_effect,"missing OpenFX filter");
    for (const auto& service:renderer.openfx_filters())
        require(service.rfind("openfx.",0)==0,"only OpenFX services in picker");
    scene.tracks[0].effects = {effect("bad", "unknown.service", {})};
    expect_error(renderer, scene, RenderErrorCode::unsupported_effect, "unknown enabled service");
    scene.tracks[0].effects[0].enabled = false;
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "disabled unknown service");
}

void lifetime_and_failure_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    scene.tracks[0].clips = {clip("red", "red")};
    const auto owned = renderer.render(scene, 0);
    renderer.clear_cache();
    solid(owned, {255, 0, 0, 255}, "owned image remains valid after MLT frame and decoder destruction");
    scene.media[0].state = MediaState::preparing;
    expect_error(renderer, scene, RenderErrorCode::media_not_ready, "preparing media cannot export stale frame");
    scene.tracks[0].clips[0].mapping.source_origin = Time(-2);
    expect_error(renderer, scene, RenderErrorCode::media_not_ready, "unknown preparation origin cannot become a transparent fallback");
    scene.tracks[0].clips[0].mapping.source_origin = Time(0);
    scene.media[0].state = MediaState::ready;
    scene.media[0].path = (root / "not-present.mkv").string();
    expect_error(renderer, scene, RenderErrorCode::missing_media, "missing media cannot export stale frame");
    auto preview = scene;
    preview.tracks[0].clips.push_back(clip("other", "blue"));
    std::string warning;
    solid(renderer.preview(preview, 0, warning), {0, 0, 255, 255}, "late file loss leaves other video visible");
    if (warning.find("not-present.mkv") == std::string::npos) throw std::runtime_error("missing path in preview warning");
    expect_error(renderer, scene, RenderErrorCode::missing_media, "preview changed export validation");
    scene.tracks[0].clips[0].source_id = "broken";
    expect_error(renderer, scene, RenderErrorCode::decode_failed, "broken media cannot export test card");
    scene.tracks[0].clips[0].source_id = "blue";
    scene.media[1].frame_rate = Rational(30);
    expect_error(renderer, scene, RenderErrorCode::decode_failed, "wrong declared source fps cannot reinterpret time");
    scene.media[1].frame_rate = Rational(25);
    scene.tracks[0].clips[0].source_id = "mutable";
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "mutable fixture before modification");
    { std::ofstream changed(root / "mutable.mkv", std::ios::app | std::ios::binary); changed << "changed"; }
    expect_error(renderer, scene, RenderErrorCode::media_changed, "changed asset cannot reuse cached decoder");
    auto second_scene = scene_for(root);
    second_scene.tracks[0].clips = {clip("blue", "blue")};
    Renderer second;
    auto concurrent = std::async(std::launch::async, [&second, second_scene] { return second.render(second_scene, 0); });
    // Use separate snapshots: render never retains the caller's mutable scene.
    auto first_scene = scene_for(root);
    first_scene.tracks[0].clips = {clip("white", "white")};
    solid(renderer.render(first_scene, 0), {255, 255, 255, 255}, "first serialized renderer");
    const auto concurrent_result = concurrent.get();
    solid(concurrent_result, {0, 0, 255, 255}, "second serialized renderer produced the correct owned image");
}

void bounded_resource_tests(const std::filesystem::path& root) {
    Renderer renderer;
    auto scene = scene_for(root);
    for (const auto dimensions : {std::array<int, 2>{4097, 16}, {16, 4097},
                                  {4096, 2305}, {2305, 4096}}) {
        scene.width = dimensions[0];
        scene.height = dimensions[1];
        expect_error(renderer, scene, RenderErrorCode::invalid_scene,
                     "oversized canvas fails before allocating surfaces");
    }
    scene.width = RendererLimits::max_canvas_dimension;
    scene.height = 1;
    auto landscape = renderer.render(scene, 0);
    require(landscape.width == scene.width && landscape.rgba.size() == 4096 * 4,
            "canvas edge limit is inclusive");
    scene.width = 1;
    scene.height = RendererLimits::max_canvas_dimension;
    auto portrait = renderer.render(scene, 0);
    require(portrait.height == scene.height && portrait.rgba.size() == 4096 * 4,
            "portrait canvas uses the same edge limit");
    scene = scene_for(root);
    scene.tracks[0].clips = {clip("resource-clip", "red")};
    scene.media[0].width = RendererLimits::max_source_dimension + 1;
    expect_error(renderer, scene, RenderErrorCode::invalid_scene, "oversized source has its own limit");
    require(renderer.decoder_cache_stats().resident_decoders == 0,
            "invalid source metadata does not leave an empty cache entry");

    // Distinct real files and asset ids exercise producer destruction and
    // reopening; alternating known pixels detect stale frames after eviction.
    scene = scene_for(root);
    scene.media.clear();
    const auto count = RendererLimits::max_cached_decoders * 2 + 3;
    for (std::size_t index = 0; index < count; ++index) {
        MediaAsset asset;
        asset.id = "cache-" + std::to_string(index);
        const auto path = root / (asset.id + ".mkv");
        std::filesystem::copy_file(root / (index % 2 ? "blue.mkv" : "red.mkv"), path);
        asset.path = path.u8string();
        asset.width = asset.height = 16;
        asset.frame_rate = Rational(25);
        scene.media.push_back(asset);
    }
    auto render_asset = [&](std::size_t index) {
        scene.tracks[0].clips = {clip("resource-clip", scene.media[index].id)};
        auto frame = renderer.render(scene, 0);
        const Color expected = index % 2 ? Color{0, 0, 255, 255} : Color{255, 0, 0, 255};
        pixel(frame, 8, 8, expected, "bounded cache decodes the selected real source");
        const auto stats = renderer.decoder_cache_stats();
        require(stats.resident_decoders <= RendererLimits::max_cached_decoders,
                "resident producer count never exceeds its bound");
        require(stats.resident_source_pixels <= RendererLimits::max_cached_source_pixels,
                "resident source pixel count never exceeds its bound");
        return frame;
    };
    Frame owned;
    for (std::size_t index = 0; index < RendererLimits::max_cached_decoders; ++index)
        owned = render_asset(index);
    auto stats = renderer.decoder_cache_stats();
    require(stats.resident_decoders == RendererLimits::max_cached_decoders
                && stats.opened_decoders == RendererLimits::max_cached_decoders
                && stats.evicted_decoders == 0,
            "cache fills without early eviction");
    render_asset(0); // Refresh the earliest entry, making entry 1 the LRU.
    render_asset(RendererLimits::max_cached_decoders);
    stats = renderer.decoder_cache_stats();
    require(stats.opened_decoders == RendererLimits::max_cached_decoders + 1
                && stats.evicted_decoders == 1,
            "one extra source evicts exactly one producer");
    render_asset(0);
    require(renderer.decoder_cache_stats().opened_decoders == stats.opened_decoders,
            "recently used producer survives eviction");
    render_asset(1);
    require(renderer.decoder_cache_stats().opened_decoders == stats.opened_decoders + 1,
            "least recently used producer is reopened on demand");
    for (std::size_t index = RendererLimits::max_cached_decoders + 1; index < count; ++index)
        render_asset(index);
    renderer.clear_cache();
    require(renderer.decoder_cache_stats().resident_decoders == 0
                && renderer.decoder_cache_stats().resident_source_pixels == 0,
            "explicit cache clearing releases all retained producers and their budget");
    pixel(owned, 8, 8, {0, 0, 255, 255}, "owned frame survives producer eviction and cache clearing");
}
} // namespace

void adjustment_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    auto base = clip("base","solid",0,4);
    base.kind = LayerKind::solid;
    auto adjustment = clip("adjust","adjustment",1,3);
    adjustment.kind = LayerKind::adjustment;
    adjustment.effects = {effect("dark","reamier.brightness",{{"gain",0}})};
    adjustment.fade_in = TimeRange{1,2};
    scene.tracks[0].clips = {adjustment};
    VideoTrack lower;
    lower.id = "lower";
    lower.clips = {base};
    scene.tracks.push_back(lower);
    solid(renderer.render(scene,0), {255,255,255,255}, "before adjustment");
    solid(renderer.render(scene,Time(3,2)), {128,128,128,255}, "adjustment fade");
    solid(renderer.render(scene,2), {0,0,0,255}, "adjustment full");
    solid(renderer.render(scene,3), {255,255,255,255}, "exclusive adjustment end");
    scene.tracks[0].clips[0].opacity = .25;
    solid(renderer.render(scene,2), {191,191,191,255}, "adjustment volume");
    VideoTrack folder;
    folder.id = "folder";
    scene.tracks[0].folder = folder.id;
    scene.tracks.insert(scene.tracks.begin(),folder);
    solid(renderer.render(scene,2), {255,255,255,255}, "folder isolates adjustment");
    scene.tracks.back().folder = folder.id;
    solid(renderer.render(scene,2), {191,191,191,255}, "adjust inside folder");
    auto control = clip("control","null");
    control.kind = LayerKind::controller;
    control.effects = {effect("offset","reamier.transform",{{"translate_x",8}})};
    scene.tracks[0].clips.push_back(control);
    scene.tracks[1].clips[0].parent = control.id;
    auto masked = renderer.render(scene,2);
    pixel(masked,0,0,{255,255,255,255},"parent moves mask outside null lifetime");
    pixel(masked,9,0,{191,191,191,255},"mask covers right side");
    scene.tracks[0].clips[0].parent = adjustment.id;
    expect_error(renderer,scene,RenderErrorCode::invalid_scene,"parent cycle");
    scene.tracks[0].clips.clear();
    scene.tracks[1].clips.clear();
    scene.tracks[2].clips[0].owner = "nested";
    auto comp = clip("comp","nested",5,9);
    comp.kind = LayerKind::composition;
    comp.mapping.timeline_origin = 5;
    scene.tracks[0].clips.push_back(comp);
    solid(renderer.render(scene,2),{0,0,0,0},"composition members hidden");
    solid(renderer.render(scene,6),{255,255,255,255},"composition local time");
    {
        auto freeze=scene;
        freeze.bake_owner="nested";
        solid(renderer.render(freeze,1),{255,255,255,255},"isolated composition bake");
        freeze.bake_owner.clear();
        freeze.baked=[](const Clip&,Time t,int& w,int& h) {
            w=h=1;
            return t==Time(1) ? std::vector<std::uint8_t>{255,0,0,255} : std::vector<std::uint8_t>{};
        };
        solid(renderer.render(freeze,6),{255,0,0,255},"proxy follows composition local time");
        freeze.tracks[0].clips[0].opacity=0.5;
        solid(renderer.render(freeze,6),{128,0,0,128},"instance opacity after proxy");
        freeze.baked={};
        solid(renderer.render(freeze,6),{128,128,128,128},"toggle restores source");
    }
    {
        auto configured=scene;
        configured.working[""]={1,1};
        configured.working["nested"]={4,2};
        auto& source=configured.tracks[2].clips[0];
        source.effects={effect("half","reamier.brightness",{{"gain",.5}})};
        solid(renderer.render(configured,6),{188,188,188,255},"linear composition into sRGB",1);
        configured.tracks[0].clips[0].boundary=bypass_color;
        solid(renderer.render(configured,6),{128,128,128,255},"instance bypass",1);
        configured.tracks[0].clips[0].boundary=automatic_view;
        source.effects={effect("up","reamier.brightness",{{"gain",4}}),
                        effect("down","reamier.brightness",{{"gain",.125}})};
        auto hdr=configured;
        hdr.bake_owner="nested";
        hdr.tracks[2].clips[0].effects.pop_back();
        std::vector<float> captured;
        hdr.capture=[&](std::vector<float> p){captured=std::move(p);};
        renderer.render(hdr,1);
        require(captured.at(0)==4.f && captured.at(3)==1.f,"capture must preserve HDR before output");
        auto substituted=configured;
        substituted.float_baked=[&](const Clip&,Time,int& w,int& h){
            w=hdr.width;h=hdr.height;return captured;
        };
        substituted.tracks[0].clips[0].boundary=bypass_color;
        substituted.working[""]={4,2};
        substituted.tracks[0].clips[0].effects={effect("after","reamier.brightness",{{"gain",.125}})};
        require(renderer.render(substituted,6).rgba==renderer.render(configured,6).rgba,
                "HDR proxy must preserve highlights until the parent effect");
        solid(renderer.render(configured,6),{188,188,188,255},"preserve float highlights",1);
    }
    scene.tracks[2].clips[0].owner.clear();
    scene.tracks[0].clips.clear();
    scene.tracks[1].clips = {adjustment};
    auto second = adjustment;
    second.id = second.participant_id = "adj2";
    second.effects.front().id = "second";
    second.opacity = .5;
    scene.tracks[1].clips[0].opacity = .5;
    scene.tracks[1].clips.push_back(second);
    solid(renderer.render(scene,2),{64,64,64,255},"overlapping adjustments stack independently");
    scene.tracks[1].enabled = false;
    solid(renderer.render(scene,2),{255,255,255,255},"track mute bypasses adjustments");
    scene.tracks[1].enabled = true;
    scene.tracks[0].enabled = false;
    solid(renderer.render(scene,2),{0,0,0,0},"folder mute hides subtree");
    scene.tracks[0].enabled = true;
    scene.tracks[0].solo = true;
    solid(renderer.render(scene,2),{64,64,64,255},"folder solo includes descendants");
    scene.tracks[1].clips.clear();
    scene.tracks[0].effects = {effect("group","reamier.opacity",{{"value",.25}})};
    solid(renderer.render(scene,2),{64,64,64,64},"folder FX applied once");
    comp.owner = comp.source_id;
    scene.tracks[0].clips.push_back(comp);
    expect_error(renderer,scene,RenderErrorCode::invalid_scene,"composition cycle");

}

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Fixture directory argument is required");
        const std::filesystem::path root(argv[1]);
        Renderer renderer;
#ifdef REAMIER_EXR
        {
            auto scene=scene_for(root);
            const auto path=(root/"highlights.exr").string();
            {
                Imf::Rgba pixels[256];
                for(auto& p:pixels) p=Imf::Rgba(4.f,0.f,0.f,1.f);
                Imf::RgbaOutputFile file(path.c_str(),16,16,Imf::WRITE_RGBA);
                file.setFrameBuffer(pixels,1,16);
                file.writePixels(16);
            }
            scene.working[""]={4,2};
            auto& asset=scene.media.front();
            asset.is_still_image=true;
            asset.exr_path=path;
            auto layer=clip("hdr",asset.id);
            layer.effects={effect("exposure","reamier.brightness",{{"gain",.125}})};
            scene.tracks.front().clips={layer};
            solid(renderer.render(scene,0),{188,0,0,255},"EXR retains highlight above one",1);
        }
#endif
        merge_tests(renderer);
        effect_tests(renderer, root);
        static_prefix_tests();
        raw_graph_tests();
        adjustment_tests(renderer, root);
        source_decode_diagnostics_tests(root);
        time_and_decode_tests(renderer, root);
        leading_hold_tests(renderer, root);
        trailing_hold_tests(renderer, root);
        composition_tests(renderer, root);
        still_image_tests(renderer, root);
        lifetime_and_failure_tests(renderer, root);
        bounded_resource_tests(root);
        std::cout << "Renderer pixel/lifetime checks passed: " << checks << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Renderer test failed: " << error.what() << '\n';
        return 1;
    }
}

