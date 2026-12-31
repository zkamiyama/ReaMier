// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/renderer.hpp"
#include "reamier/raw_inputs.hpp"
#include "reamier/pipeline_activity.hpp"
#include "reamier/viewer_perf.hpp"
#include "point_effects.hpp"
#include "reamier/point_registry.hpp"
#include "spatial_effects.hpp"
#include "gpu_compositor.hpp"
#include "vulkan_timeline.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cstdlib>
#ifdef REAMIER_EXR
#include <OpenEXR/ImfRgbaFile.h>
#endif
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <sstream>
#include <thread>
#include <chrono>

using namespace reamier;
namespace {
detail::GpuConfig gpu_fixture(bool allow_software,bool force_software=false) {
    detail::GpuConfig config;
    config.allow_software=allow_software;
    config.force_software=force_software;
    return config;
}
int checks = 0, cases = 0, auto_cases = 0, maximum_error = 0;
void require(bool ok, const std::string& message) { ++checks; if (!ok) throw std::runtime_error(message); }
// Run these without a driver, including on machines with no Vulkan device.
VKAPI_ATTR VkResult VKAPI_CALL fake_wait(VkDevice,const VkSemaphoreWaitInfo*,std::uint64_t) {
    return VK_SUCCESS;
}
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL only_khr(VkDevice,const char* name) {
    return std::strcmp(name,"vkWaitSemaphoresKHR")==0 ?
        reinterpret_cast<PFN_vkVoidFunction>(fake_wait) : nullptr;
}
VKAPI_ATTR VkResult VKAPI_CALL fail_create(VkDevice,const VkSemaphoreCreateInfo*,
        const VkAllocationCallbacks*,VkSemaphore*) {
    return VK_ERROR_OUT_OF_DEVICE_MEMORY;
}
void test_timeline_capabilities() {
    using namespace reamier::detail;
    VkPhysicalDeviceFeatures2 root{};
    root.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    VkPhysicalDeviceVulkan12Features core{};
    core.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    VkPhysicalDeviceTimelineSemaphoreFeatures ext{};
    ext.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;
    require(!timeline_feature(nullptr) && !timeline_feature(&root),"missing published feature");
    root.pNext=&core;
    require(!timeline_feature(&root),"disabled core timeline");
    core.timelineSemaphore=VK_TRUE;
    require(timeline_feature(&root),"core timeline");
    core.pNext=&ext;
    require(!timeline_feature(&root),"conflicting timeline evidence");
    ext.timelineSemaphore=VK_TRUE;
    require(timeline_feature(&root),"duplicate libplacebo feature structs");
    root.pNext=&ext;
    require(timeline_feature(&root),"KHR timeline");
    ext.pNext=&root;
    require(!timeline_feature(&root),"malformed feature cycle");
    const char* names[]={"VK_KHR_swapchain",nullptr,VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME};
    require(!timeline_extension(nullptr,0) && !timeline_extension(names,2) && timeline_extension(names,3),
            "only the enabled KHR extension is evidence");
    require(!create_timeline(nullptr,fail_create),"creation failure must discard the timeline");
    require(!timeline_wait(nullptr,only_khr,true,false,true) &&
            !timeline_wait(nullptr,only_khr,false,true,false) &&
            timeline_wait(nullptr,only_khr,false,true,true)==fake_wait &&
            timeline_wait(nullptr,only_khr,true,true,true)==fake_wait,"wait entry point routing");
}
std::string quoted(const std::string& input) {
    std::ostringstream out; out << '"';
    for (unsigned char ch : input) {
        if (ch == '"' || ch == '\\') out << '\\' << ch;
        else if (ch < 32) { const char* digits = "0123456789abcdef"; out << "\\u00" << digits[ch >> 4] << digits[ch & 15]; }
        else out << ch;
    }
    out << '"'; return out.str();
}
void report(const std::filesystem::path& path, const RendererDiagnostics& d, bool success,
            const std::string& error, bool fallback, bool auto_software) {
    std::ofstream out(path);
    out << "{\n  \"success\": " << (success ? "true" : "false")
        << ",\n  \"requested_backend\": " << quoted(d.requested_backend == RenderBackend::gpu ? "gpu" : d.requested_backend == RenderBackend::automatic ? "auto" : "cpu")
        << ",\n  \"active_backend\": " << quoted(d.active_backend)
        << ",\n  \"gpu_available\": " << (d.gpu_available ? "true" : "false")
        << ",\n  \"hardware_accelerated\": " << (d.hardware_accelerated ? "true" : "false")
        << ",\n  \"software_vulkan\": " << (d.software_vulkan ? "true" : "false")
        << ",\n  \"gpu_shared_device\": " << (d.gpu_shared_device ? "true" : "false")
        << ",\n  \"gpu_timeline\": " << (d.gpu_timeline ? "true" : "false")
        << ",\n  \"vk_vendor\": " << quoted(d.vk_vendor)
        << ",\n  \"vk_renderer\": " << quoted(d.vk_renderer)
        << ",\n  \"vk_version\": " << quoted(d.vk_version)
        << ",\n  \"fallback_reason\": " << quoted(d.fallback_reason)
        << ",\n  \"gpu_frames\": " << d.gpu_frames << ",\n  \"cpu_frames\": " << d.cpu_frames
        << ",\n  \"gpu_attempts\": " << d.gpu_attempts
        << ",\n  \"cases\": " << cases << ",\n  \"checks\": " << checks
        << ",\n  \"parity_max_error\": " << maximum_error
        << ",\n  \"failure_fallback_verified\": " << (fallback ? "true" : "false")
        << ",\n  \"software_auto_selected\": " << (auto_software ? "true" : "false")
        << ",\n  \"error\": " << quoted(error) << "\n}\n";
}
MediaAsset asset(const std::filesystem::path& root, const std::string& name, int width = 16, int height = 16) {
    MediaAsset value;
    value.id = name; value.path = (root / (name + ".mkv")).u8string();
    value.width = width; value.height = height; value.frame_rate = Rational(25);
    value.logical_extent = TimeRange{Time(0), Time(1)};
    return value;
}
Clip clip(const std::string& source, const std::string& id = "clip") {
    Clip value;
    value.id = id; value.take_id = id; value.participant_id = id; value.source_id = source;
    value.range = {Time(0), Time(1)};
    return value;
}
Scene scene(const std::filesystem::path& root) {
    Scene result; result.width = result.height = 16; result.frame_rate = Rational(25);
    for (const auto name : {"red", "blue", "half-red", "half-blue", "clear", "sequence"}) result.media.push_back(asset(root, name));
    result.media.push_back(asset(root, "pattern", 13, 9));
    VideoTrack track; track.id = "track"; track.clips.push_back(clip("red")); result.tracks.push_back(track);
    return result;
}
Effect effect(const std::string& service, std::map<std::string, double> parameters) {
    Effect result; result.id = service; result.service = service; result.parameters = std::move(parameters); return result;
}
Frame compare(Renderer& cpu, Renderer& gpu, const Scene& value, Time time, const std::string& label, int tolerance = 1) {
    const auto expected = cpu.render(value, time), actual = gpu.render(value, time);
    require(expected.width == actual.width && expected.height == actual.height && expected.rgba.size() == actual.rgba.size(), label + ": dimensions differ");
    for (std::size_t i = 0; i < expected.rgba.size(); ++i) {
        const int difference = std::abs(static_cast<int>(expected.rgba[i]) - actual.rgba[i]);
        maximum_error = std::max(maximum_error, difference);
        require(difference <= tolerance, label + ": pixel " + std::to_string(i / 4) + " channel " + std::to_string(i % 4)
                + " expected " + std::to_string(expected.rgba[i]) + " actual " + std::to_string(actual.rgba[i]));
        if (i % 4 != 3) require(actual.rgba[i] <= actual.rgba[(i / 4) * 4 + 3], label + ": non-premultiplied output");
    }
    if(gpu.diagnostics().requested_backend==RenderBackend::automatic) ++auto_cases;
    else ++cases;
    return actual;
}
void uniform(const Frame& frame, std::array<int, 4> expected, const std::string& label) {
    for (std::size_t i = 0; i < frame.rgba.size(); ++i)
        require(std::abs(static_cast<int>(frame.rgba[i]) - expected[i % 4]) <= 1, label + ": independently expected color differs");
}
void test_effect_pipelines(const std::filesystem::path& root,RendererOptions options) {
    using namespace std::chrono;
    // Only exercise persistence in the isolated directory created by the test driver.
    const auto* cachePath=std::getenv("REAMIER_KERNEL_CACHE");
    const auto dir=root/"kernels";
    const bool isolated=cachePath && std::filesystem::u8path(cachePath)==dir;
    auto activity=std::make_shared<pipeline::Activity>();
    options.pipeline_activity=activity;
    auto work=spatial_fixture::source(spatial_fixture::pattern());
    auto& effects=work.tracks.front().effects;
    effects={effect("reamier.gaussian_blur",{{"radius",2},{"sigma",1.35},{"edges",1}})};
    std::vector<float> expected;
    {
        Renderer renderer(options);
        perf::Sample sample;
        perf::Binding bind(&sample);
        expected=point_fixture::capture(renderer,work);
        require(activity->demanded==1 && !activity->effect && !activity->prepared,
                "one cold pipeline for both blur passes, no speculative work without permission");
        effects.front().parameters["radius"]=3;
        require(point_fixture::capture(renderer,work)!=expected && activity->demanded==1,
                "slider values must not change the pipeline key");
        require(sample.read()[unsigned(perf::Stage::effect_pipeline)].count==1,
                "missing or duplicated cold pipeline measurement");
        effects.front().parameters["radius"]=2;
        require(renderer.diagnostics().gpu_frames==2,"spatial cache test fell back to CPU");
    }
    std::atomic<bool> spare{false};
    activity->spare=[&]{return spare.load();};
    {
        Renderer renderer(options);
        require(point_fixture::capture(renderer,work)==expected,"warm cache changed blur pixels");
        require((!isolated || activity->restored) && activity->demanded==2,"new renderer did not import the spatial cache");
        activity->allow(true);
        std::this_thread::sleep_for(milliseconds(310));
        require(!activity->prepared && !activity->allowed(),"CPU gate or expiring permit ignored");
        spare=true;
        const auto deadline=steady_clock::now()+seconds(10);
        while(!activity->prepared && steady_clock::now()<deadline) {
            activity->allow(true);
            std::this_thread::sleep_for(milliseconds(15));
        }
        activity->allow(false);
        require(activity->prepared && !activity->effect,"no idle warmup or idle job announced as foreground");
        effects={effect("reamier.box_blur",{{"radius_x",1},{"radius_y",2}})};
        point_fixture::capture(renderer,work);
        require(activity->demanded==2 && renderer.diagnostics().gpu_frames==2,
                "foreground failed to reuse the prepared Box Blur");
    }
    if(isolated) {
        // Driver payloads may be megabytes per specialization. The two
        // blur IDs must persist independently even on a header-only driver.
        unsigned files=0;
        for(const auto& entry:std::filesystem::directory_iterator(dir))
            if(entry.path().extension()==".fxcache" && entry.is_regular_file())++files;
        require(files>=2,"Gaussian Blur and Box Blur shared one pipeline cache file");
    }
    // Simulate a driver call already running when the Viewer closes. A
    // completely unrelated renderer must still be able to acquire MLT.
    {
        auto pending=std::make_shared<pipeline::Activity>();
        options.pipeline_activity=pending;
        std::promise<void> entered,release;
        auto seen=entered.get_future();
        auto gate=release.get_future().share();
        pending->spare=[&]{entered.set_value();gate.wait();return false;};
        auto held=std::make_unique<Renderer>(options);
        point_fixture::capture(*held,work);
        require(!isolated || pending->restored==1,"fresh Box Blur request did not import exactly its own cache");
        const auto limit=steady_clock::now()+seconds(5);
        while(steady_clock::now()<limit) {
            pending->allow(true);
            if(seen.wait_for(milliseconds(30))==std::future_status::ready)break;
        }
        pending->allow(false);
        const bool started=seen.wait_for(milliseconds(0))==std::future_status::ready;
        auto closing=std::async(std::launch::async,[&]{held.reset();});
        const bool draining=closing.wait_for(milliseconds(100))==std::future_status::timeout;
        auto other=std::async(std::launch::async,[]{Renderer independent;});
        const bool concurrent=other.wait_for(seconds(3))==std::future_status::ready;
        release.set_value();
        closing.get(); other.get();
        require(started && draining && concurrent,"effect compiler shutdown blocked the MLT factory");
    }
    if(!isolated)return;
    bool corrupted=false;
    for(const auto& entry:std::filesystem::directory_iterator(dir)) {
        if(entry.path().extension()!=".fxcache")continue;
        std::ofstream(entry.path(),std::ios::binary|std::ios::trunc)<<"truncated";
        corrupted=true;
    }
    require(corrupted,"no spatial cache persisted");
    options.pipeline_activity=std::make_shared<pipeline::Activity>();
    Renderer fresh(options);
    effects={effect("reamier.gaussian_blur",{{"radius",2},{"sigma",1.35},{"edges",1}})};
    require(point_fixture::capture(fresh,work)==expected && !options.pipeline_activity->restored &&
            fresh.diagnostics().gpu_frames==1,"corrupt pipeline cache was trusted or broke GPU rendering");
}
void test_paused_inputs(const std::filesystem::path& root,bool software,detail::GpuCompositor& reference) {
    auto cfg=gpu_fixture(software);
    cfg.preview_quota=std::make_shared<preview_ram::Quota>();
    cfg.preview_quota->configure(64u<<20,false);
    detail::GpuCompositor warm(cfg);
    auto s=scene(root);
    auto graph=std::make_shared<raw::Graph>();
    graph->interactive=true;
    graph->animated={"reamier.transform"};
    graph->media={{"sequence","original"},{"red","red"},{"blue","blue"}};
    s.raw_graph=graph;
    s.tracks.clear();
    for(const auto name:{"sequence","red","blue"}) {
        VideoTrack tr;tr.id=name;tr.clips={clip(name,std::string(name)+"-clip")};
        s.tracks.push_back(tr);
    }
    s.tracks[1].opacity=.5;
    auto& top=s.tracks[0];
    auto& c=top.clips[0];
    c.effects={effect("reamier.transform",{{"translate_x",.5}})};
    std::atomic<int> reads{0};
    const auto decode=[&](const Clip& layer,Time t) {
        ++reads;
        auto f=std::make_shared<DecodedFrame>();
        f->width=f->height=16;
        const auto seed=(video_source_time(s,layer,t)*25).floor()*13+
            (layer.source_id=="sequence"?(graph->media.at("sequence")=="original"?19:52):
             layer.source_id=="red"?97:193);
        for(int i=0;i<16*16*4;++i)f->rgba.push_back(static_cast<std::uint8_t>(i*31+seed));
        return f;
    };
    detail::GpuWork work;work.workers=2;work.budget=1u<<20;
    const auto check=[&](Time t,int expectedReads,const char* label) {
        Scene cold=s;cold.raw_graph.reset();
        const auto expected=reference.render(cold,t,decode);
        reads=0;
        const auto result=warm.render(s,t,decode,{},{},{},nullptr,work);
        require(result.rgba==expected.rgba,std::string(label)+" changed pixels");
        require(reads==expectedReads,std::string(label)+" unexpected source reads "+std::to_string(reads));
        if(!expectedReads)require(!warm.info().uploads,std::string(label)+" repeated upload");
    };
    for(int depth:{1,2,3,4}) {
        s.working[""]={depth,2};
        check(0,3,"paused warm-up");
        const auto before=warm.info();
        c.effects[0].parameters["translate_x"]+=.75;
        check(0,0,"opaque clip drag");
        require(warm.info().raw_group_hits==before.raw_group_hits+1 &&
                warm.info().raw_stage_hits==before.raw_stage_hits+1,"paused group and source were not reused");
        // Clear the track, transform, blend twice, convert and output. The
        // two RAW inputs must not need their own scratch clear dispatches.
        require(warm.info().dispatches<=6,"paused inputs were copied into scratch");
        c.opacity=.65;
        c.effects[0].parameters["translate_x"]-=1.5;
        check(0,0,"translucent clip drag");
        Scene cold=s;cold.raw_graph.reset();
        std::vector<float> expected,actual;
        work.capture=&expected;
        reference.render(cold,0,decode,{},{},{},nullptr,work);
        reads=0;
        work.capture=&actual;
        warm.render(s,0,decode,{},{},{},nullptr,work);
        work.capture=nullptr;
        require(!reads && expected.size()==16*16*4 && actual.size()==expected.size() &&
                !std::memcmp(actual.data(),expected.data(),expected.size()*sizeof(float)),
                "paused edit changed RAW working channels");
        c.opacity=1;
    }
    top.effects.swap(c.effects);
    top.effects[0].parameters["scale_x"]=1.125;
    check(0,0,"track drag");
    check(Time(1,25),3,"seek");
    c.mapping.source_origin=Time(1,25);
    check(Time(1,25),1,"trim");
    graph->media["sequence"]="replacement";
    check(Time(1,25),1,"replace");
    check(Time(1,25),0,"replaced hit");
    s.playback_epoch=1;
    check(Time(1,25),3,"playing drag after paused cache hit");
    check(Time(2,25),3,"advancing drag");
    check(Time(2,25),3,"playing drag must not fill paused RAW planes");
    s.playback_epoch=0;
    graph->interactive=false;
    check(Time(1,25),3,"resume playback");
    graph->interactive=true;
    cfg.preview_quota->configure(0,false);
    check(Time(1,25),3,"history disabled");
    cfg.preview_quota->configure(64u<<20,false);
    for(auto& m:s.media)m.is_still_image=true;
    top.effects.swap(c.effects);
    c.effects[0].parameters={{"translate_y",.5}};
    auto sink=[](VulkanPreview,int,int) {};
    warm.render(s,0,decode,{},sink);
    c.effects[0].parameters["translate_y"]=1.25;
    reads=0;
    warm.render(s,0,decode,{},sink);
    require(!reads && warm.info().tiles==1 && warm.info().dispatches<=6,
            "vertical still drag lost its full-plane reads");
    // At the minimum GPU budget the full FP32 working set exceeds the cap,
    // while the output and a strip at a time fit. Never expose partial strips.
    cfg.working_limit=16u<<20;
    detail::GpuCompositor limited(cfg);
    s.width=640;s.height=384;
    int delivered=0;
    auto assembled=[&](VulkanPreview view,int w,int h) {
        require(view.buffer && w==s.width && h==s.height,"partial edit under GPU pressure");
        ++delivered;
    };
    limited.render(s,0,decode,{},assembled);
    require(delivered==1 && limited.info().tiles>1 && limited.info().peak_bytes<=cfg.working_limit,
            "a budget-limited edit needs one assembled GPU frame");
    // Here the working planes alone fit. Source staging makes the full
    // attempt fail after recording starts, before a frame can be published.
    s.width=512;s.height=320;
    auto large=std::make_shared<DecodedFrame>();
    large->width=1536;large->height=1024;
    large->rgba.resize(1536*1024*4,255);
    for(auto& m:s.media){m.width=large->width;m.height=large->height;}
    limited.render(s,0,[&](const Clip&,Time){return large;},{},assembled);
    require(delivered==2 && limited.info().retries==1 && limited.info().tiles>1 &&
            limited.info().peak_bytes<=cfg.working_limit,"failed to retry a large upload in strips");
}
}

int main(int argc, char** argv) {
    if (argc != 4) { std::cerr << "gpu_tests FIXTURES optional|software|hardware DIAGNOSTICS_JSON\n"; return 2; }
    const auto root = std::filesystem::u8path(argv[1]), diagnostics_path = std::filesystem::u8path(argv[3]);
    const std::string device = argv[2];
    std::unique_ptr<Renderer> gpu;
    bool fallback_verified = false, auto_software = false;
    try {
        test_timeline_capabilities();
        Renderer cpu;
        const RendererOptions options{RenderBackend::gpu, device == "software"};
        static std::thread::id queue_owner;
        auto isolated=options;
        isolated.worker_start=[]() noexcept {queue_owner=std::this_thread::get_id();};
        gpu = std::make_unique<Renderer>(isolated);
        auto value = scene(root);
        uniform(compare(cpu, *gpu, value, Time(0), "opaque source"), {255, 0, 0, 255}, "red");
        const auto initial = gpu->diagnostics();
        if (initial.gpu_frames) {
            test_effect_pipelines(root,options);
            // Construction synchronizes with the worker's ready promise.
            require(queue_owner!=std::thread::id{} && queue_owner!=std::this_thread::get_id(),
                    "GPU worker initialization did not run on its dedicated thread");
            if(device=="software") {
                detail::GpuCompositor owned(gpu_fixture(true,true));
                auto work=scene(root);
                auto& c=work.tracks.front().clips.front();
                c.kind=LayerKind::solid; c.rgb=0xff0000;
                for(int i=0;i<860;++i)
                    c.effects.push_back(effect("reamier.brightness",{{"gain",1}}));
                uniform(owned.render(work,0,{}),{255,0,0,255},"timeline bank reuse");
                require(owned.info().timeline && owned.info().submissions>=3,"standalone timeline execution");
            }
            detail::GpuCompositor mixed(gpu_fixture(device=="software"));
            test_paused_inputs(root,device=="software",mixed);
            {
                auto art=scene(root);
                art.tracks.front().clips.front().kind=LayerKind::graphics;
                uniform(mixed.render(art,0,{}),{0,0,0,0},"clear graphics source");
            }
            if(std::getenv("REAMIER_REQUIRE_MLT_VULKAN")) {
                require(mixed.info().shared,"Missing shared MLT Vulkan device");
                require(mixed.info().timeline && initial.gpu_shared_device && initial.gpu_timeline,
                        "MLT enabled timeline semaphores but the compositor used a fence");
                auto chain=scene(root);
                auto& source=chain.tracks.front().clips.front();
                source.kind=LayerKind::solid;
                source.rgb=0xff0000;
                for(int i=0;i<860;++i)
                    source.effects.push_back(effect("reamier.brightness",{{"gain",1}}));
                for(int repeat=0;repeat<3;++repeat) {
                    const auto prev=mixed.info().timeline_completed;
                    uniform(mixed.render(chain,0,{}),{255,0,0,255},"shared timeline bank reuse");
                    // Submission counts reset at beginFrame. The semaphore must never reset.
                    require(mixed.info().submissions>=3 && mixed.info().timeline_completed==
                            prev+mixed.info().submissions,"shared timeline lost progress across frames");
                }
                detail::omit_shared_features_once=true;
                {
                    detail::GpuCompositor fallback(gpu_fixture(device=="software"));
                    require(fallback.info().shared && !fallback.info().timeline && fallback.info().available,
                            "unverified MLT features must select a fence on the same device");
                    uniform(fallback.render(chain,0,{}),{255,0,0,255},"shared fence fallback");
                    require(fallback.info().submissions>=3 && !fallback.info().timeline_completed,
                            "fence fallback must recycle both banks");
                }
                {
                    detail::GpuCompositor interrupted(gpu_fixture(device=="software"));
                    require(interrupted.info().shared && interrupted.info().timeline,"shared timeline recovery");
                    detail::inject_gpu_failure_for_testing(70);
                    bool failed=false;
                    try { interrupted.render(chain,0,{}); }
                    catch(const detail::GpuError&) { failed=true; }
                    detail::inject_gpu_failure_for_testing(-1);
                    require(failed && interrupted.info().submissions>interrupted.info().timeline_completed,
                            "failure must leave an unretired signal at destruction");
                }
                uniform(mixed.render(chain,0,{}),{255,0,0,255},"peer survives pending renderer destruction");
            }
            auto input=scene(root);
            auto& layer=input.tracks.front().clips.front();
            layer.kind=LayerKind::solid;
            layer.rgb=0xff0000;
            layer.effects={effect("openfx.fixture",{}),effect("reamier.opacity",{{"value",.5}})};
            int bridges=0;
            auto result=mixed.render(input,0,{},[&](std::vector<float>& pixels,Time,const Effect* fx,int,Working,const Clip*){
                require(fx && fx->service=="openfx.fixture" && pixels.at(0)==1.f,"incorrect bridge input");
                for (std::size_t i=0;i<pixels.size();i+=4) std::swap(pixels[i],pixels[i+1]);
                ++bridges;
            });
            require(bridges==1,"CPU island repeated");
            uniform(result,{0,128,0,128},"GPU resumed after CPU filter");
            // No bridge is supplied. Any CPU round trip fails the render.
            layer.effects.clear();
            for(const auto& spec:point_effects) {
                if(int(spec.id)<169 || int(spec.id)>183) continue;
                input.tracks.front().effects={effect(spec.service,{})};
                auto resident=mixed.render(input,Time(2,25),{});
                require(resident.rgba.size()==16*16*4,"Missing device temporal result");
            }
        }
        {
            int calls=0;
            auto sink=[&](VulkanPreview texture,int w,int h) {
                require(texture.device && texture.buffer && w==16 && h==16,"invalid borrowed preview texture");
                ++calls;
            };
            require(!cpu.present(value,0,sink) && !calls,"CPU exposed a Vulkan texture");
            if (initial.gpu_frames)
                require(gpu->present(value,0,sink) && calls==1,"direct preview did not deliver once");
            if (initial.gpu_frames) require(gpu->diagnostics().gpu_frames==initial.gpu_frames &&
                gpu->diagnostics().direct_presentations==1,"preview counted as an owned frame");
        }
        if (device != "optional") {
            require(initial.active_backend == std::string("vulkan-")+device,"Vulkan compute backend required");
            require(initial.gpu_submissions < initial.gpu_dispatches,"no Vulkan batching");
            require(initial.gpu_submissions==1,"fresh source unnecessarily split the queue");
            require(initial.gpu_frames == 1 && initial.cpu_frames == 0, "The requested Vulkan shader path did not execute: " + initial.fallback_reason);
            require(device == "software" ? initial.software_vulkan && !initial.hardware_accelerated : initial.hardware_accelerated && !initial.software_vulkan,
                    "Vulkan device does not match the requested test category");
        }

        if(initial.gpu_frames) {
            auto fused=scene(root);
            auto& stack=fused.tracks.front().effects;
            stack={effect("reamier.transform",{{"translate_x",1}}),
                   effect("reamier.brightness",{{"gain",.5}}),
                   effect("reamier.opacity",{{"value",.5}})};
            auto result=compare(cpu,*gpu,fused,0,"transform plus point stages and Over");
            require(result.rgba[0]==0 && result.rgba[3]==0 && result.rgba[4]==64 &&
                    result.rgba[7]==128,"fused transform must preserve transparent border");
            require(gpu->diagnostics().gpu_dispatches==initial.gpu_dispatches,
                    "sampling, two point stages and track Over must share a dispatch");
            stack[1].parameters["gain"]=.25;
            require(compare(cpu,*gpu,fused,0,"animated fused gain").rgba[4]==32,
                    "specialization captured a mutable gain");
        }
        if(initial.gpu_frames) {
            auto timeline=scene(root);
            auto& track=timeline.tracks.front();
            auto& fill=track.clips.front();
            fill.kind=LayerKind::solid;
            fill.rgb=0xff0000;
            auto& fx=track.effects;
            fx={effect("reamier.brightness",{{"gain",2}}),
                effect("reamier.brightness",{{"gain",.5}}),
                effect("reamier.opacity",{{"value",.5}})};
            fx[1].id="after-clamp";
            // The non-managed clamp must happen before the second gain.
            detail::GpuCompositor specialized(gpu_fixture(device=="software"));
            uniform(specialized.render(timeline,0,{}),{64,0,0,128},"generic fused clamp");
            require(specialized.info().fused==3 && !specialized.info().specialized,
                    "cold pass must fuse without waiting for a variant");
            auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
            do {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                fx[1].parameters["gain"]=.25;
                uniform(specialized.render(timeline,0,{}),{32,0,0,128},"specialized dynamic gain");
            } while(!specialized.info().specialized && std::chrono::steady_clock::now()<deadline);
            require(specialized.info().specialized==1,"asynchronous specialization never published");
            std::swap(fx[0],fx[2]);
            uniform(specialized.render(timeline,0,{}),{64,0,0,128},"reordered gain and opacity");
            require(!specialized.info().specialized,"reordered chain reused stale code");
            fx.clear();
            fill.rgb=0xff8040;
            timeline.working[""]={4,2};
            auto linear=compare(cpu,*gpu,timeline,0,"solid sRGB conversion in fill");
            uniform(linear,{255,128,64,255},"linear solid round trip");
            require(gpu->diagnostics().gpu_dispatches==7,"managed solid needs a single fill pass");
            fill.rgb=0xff0000;
            for(int d=1;d<=4;++d) {
                timeline.working[""]={d,1};
                fx.clear();
                auto baseline=compare(cpu,*gpu,timeline,0,"single pass output conversion");
                uniform(baseline,{255,0,0,255},"managed red");
                const auto outputStats=gpu->diagnostics();
                require(outputStats.gpu_fused==2,"solid fill and managed output need fused conversions");
                for(int j=0;j<7;++j) {
                    auto e=effect("reamier.brightness",{{"gain",j%2 ? 1.7 : .41}});
                    e.id="stage"+std::to_string(j);
                    fx.push_back(e);
                }
                auto result=compare(cpu,*gpu,timeline,0,"storage rounding after every fused stage");
                float v=1;
                for(int j=0;j<7;++j) v=sample_depth(v*(j%2 ? 1.7f : .41f),d);
                uniform(result,{int(std::min(1.f,v)*255+.5f),0,0,255},"independent precision oracle");
                require(gpu->diagnostics().gpu_fused==outputStats.gpu_fused+6,"capacity cut or final Over lost");
            }
        }
        {
            auto nested = scene(root);
            auto& base = nested.tracks.front();
            base.clips.front().owner = "sub";
            base.folder = "folder";
            auto fill = clip("generated","solid");
            fill.kind = LayerKind::solid;
            fill.owner = "sub";
            fill.rgb = 0x3366ff;
            fill.stack_order = 1;
            base.clips.push_back(fill);
            auto adjustment = clip("generated","adjust");
            adjustment.kind = LayerKind::adjustment;
            adjustment.owner = "sub";
            adjustment.stack_order = 2;
            adjustment.parent = "null";
            adjustment.opacity = .5;
            adjustment.effects = {effect("reamier.brightness",{{"gain",0}})};
            base.clips.push_back(adjustment);
            VideoTrack group;
            group.id = "folder";
            auto control = clip("generated","null");
            control.kind = LayerKind::controller;
            control.effects = {effect("reamier.transform",{{"translate_x",8}})};
            auto comp = clip("sub","reference");
            comp.kind = LayerKind::composition;
            group.clips = {control,comp};
            nested.tracks.insert(nested.tracks.begin(),group);
            bool refused = false;
            try { validate_scene(nested); } catch (const std::invalid_argument&) { refused = true; }
            require(refused,"cross-composition parent accepted");
            nested.tracks.front().clips.front().owner = "sub";
            auto actual = compare(cpu,*gpu,nested,0,"nested mask and folder");
            require(actual.rgba[2] == 255 && actual.rgba[62] == 128,"mask regions");
            {
                auto baked=nested;
                baked.baked=[](const Clip&,Time,int& w,int& h) {
                    w=h=1;
                    return std::vector<std::uint8_t>{0,255,0,255};
                };
                uniform(compare(cpu,*gpu,baked,0,"composition proxy"),{0,255,0,255},"green proxy");
            }
            {
                auto baked=nested;
                baked.working[""]={4,2};
                baked.working["sub"]={3,2};
                baked.float_baked=[](const Clip&,Time,int& w,int& h) {
                    w=h=1;
                    return std::vector<float>{2.f,0.f,0.f,.5f};
                };
                auto& instance=baked.tracks.front().clips.back();
                instance.effects={effect("reamier.brightness",{{"gain",.125}})};
                instance.effects.front().id="proxy-gain";
                compare(cpu,*gpu,baked,0,"HALF proxy into FLOAT working space");
            }
            for (int depth=1;depth<=4;++depth) {
                auto managed=nested;
                managed.working[""]={1,1};
                managed.working["sub"]={depth,2};
                const auto before=gpu->diagnostics().gpu_frames;
                compare(cpu,*gpu,managed,0,"managed linear masked precomp");
                if (initial.gpu_frames) require(gpu->diagnostics().gpu_frames==before+1,"managed scene fell back");
                if (initial.gpu_frames) require(gpu->diagnostics().gpu_storage_mask & (1u<<depth),"missing working format");
            }
            auto& pivot = nested.tracks.front().clips.front();
            pivot.effects.front().parameters={{"translate_x",2},{"rotation_degrees",32},{"scale_x",.5},{"scale_y",1.5}};
            auto& mask = nested.tracks.back().clips.back();
            auto matrix = parent_matrix(nested,mask,0);
            const auto unity = compose(matrix,inverse(matrix));
            for (std::size_t i=0; i<unity.size(); ++i)
                require(std::abs(unity[i]-identity_affine[i])<1e-10,"parent inverse must cancel full transform");
            auto transformed = compare(cpu,*gpu,nested,0,"rotated scaled adjustment mask");
            mask.parent.clear();
            mask.parent_keys[0] = matrix;
            require(compare(cpu,*gpu,nested,0,"baked mask").rgba==transformed.rgba,"bake changed pixels");
            nested.tracks.back().clips.resize(1);
            nested.tracks.back().clips.front().source_id="sequence";
            nested.tracks.front().clips.back().mapping.source_origin=Time(1,25);
            uniform(compare(cpu,*gpu,nested,0,"nested media seek"),{0,255,0,255},"local time decode");
            auto shared=nested;
            auto instance=shared.tracks.front().clips.back();
            instance.id=instance.take_id=instance.participant_id="instance2";
            VideoTrack top; top.id="second"; top.clips={instance};
            shared.tracks.push_back(top);
            compare(cpu,*gpu,shared,0,"same time instance reuse");
            if(initial.gpu_frames) require(gpu->diagnostics().gpu_node_hits==1,"pure instance was re-evaluated");
            shared.tracks.back().clips.front().mapping.source_origin=Time(0);
            compare(cpu,*gpu,shared,0,"distinct remapped instance");
            if(initial.gpu_frames) require(!gpu->diagnostics().gpu_node_hits,"remap reused wrong sample");
            if (initial.gpu_frames) require(gpu->diagnostics().cpu_frames==0,"nested layers bypassed GPU");
        }
        value.tracks.clear(); uniform(compare(cpu, *gpu, value, Time(0), "empty scene"), {0, 0, 0, 0}, "transparent gap");
        value = scene(root); value.tracks[0].clips[0].source_id = "clear";
        uniform(compare(cpu, *gpu, value, Time(0), "hidden straight RGB"), {0, 0, 0, 0}, "canonical transparent source");
        value = scene(root); value.tracks[0].clips[0].source_id = "sequence";
        uniform(compare(cpu, *gpu, value, Time(1, 25), "exact frame selection"), {0, 255, 0, 255}, "sequence green");
        if(initial.gpu_frames){
            auto temporal=value;
            temporal.tracks[0].clips[0].effects={effect("reamier.frame_difference",{})};
            const auto prior=gpu->diagnostics().gpu_frames;
            uniform(compare(cpu,*gpu,temporal,Time(2,25),"temporal bridge"),{0,255,255,255},"temporal difference");
            require(gpu->diagnostics().gpu_frames==prior+1,"temporal bridge used fallback");
            auto& selected=temporal.tracks[0].clips[0].effects;
            selected={effect("reamier.frame_hold",{{"frame",1}}),
                      effect("reamier.frame_hold",{{"frame",2}}),
                      effect("reamier.frame_difference",{})};
            selected[0].id="hold-green";
            selected[1].id="hold-blue";
            selected[1].properties["upstream"]="@input";
            selected[2].properties["upstream"]="hold-green";
            uniform(compare(cpu,*gpu,temporal,Time(2,25),"selected upstream stage"),
                    {0,255,255,255},"named temporal prefix");
            require(gpu->diagnostics().gpu_frames==prior+2,"selected temporal path used fallback");
            {
                auto cross=scene(root);
                VideoTrack other;
                other.id="lower";
                other.clips={clip("blue","source")};
                auto inv=effect("reamier.invert",{});
                inv.id="source|first";
                other.clips[0].effects={inv};
                inv.id="lower|second";
                other.effects={inv};
                cross.tracks.push_back(other);
                auto hold=effect("reamier.frame_hold",{});
                hold.properties["upstream"]="@node:source|first";
                cross.tracks[0].clips[0].effects={hold};
                const auto before=gpu->diagnostics().gpu_frames;
                uniform(compare(cpu,*gpu,cross,Time(2,25),"external take stage"),{255,255,0,255},"take prefix");
                cross.tracks[0].clips[0].effects[0].properties["upstream"]="@node:lower|second";
                uniform(compare(cpu,*gpu,cross,Time(2,25),"external track stage"),{0,0,255,255},"track endpoint");
                require(gpu->diagnostics().gpu_frames==before+2,"external input fallback");
            }
            auto trackTime=value;
            for(const auto& spec:point_effects) {
                if(int(spec.id)<169 || int(spec.id)>183) continue;
                trackTime.tracks[0].effects={effect(spec.service,{})};
                const auto frames=gpu->diagnostics().gpu_frames;
                compare(cpu,*gpu,trackTime,Time(2,25),spec.service);
                require(gpu->diagnostics().gpu_frames==frames+1,"temporal GPU fallback");
            }
            trackTime.tracks[0].effects={effect("reamier.stabilization",{{"similarity",1}})};
            const auto fitFrames=gpu->diagnostics().gpu_frames;
            compare(cpu,*gpu,trackTime,Time(2,25),"rotation and scale");
            require(gpu->diagnostics().gpu_frames==fitFrames+1,"similarity GPU fallback");
            trackTime.tracks[0].effects={effect("reamier.frame_difference",{})};
            uniform(compare(cpu,*gpu,trackTime,Time(2,25),"track prefix"),{0,255,255,255},"track difference");
            auto overlay=value;
            VideoTrack upper; upper.id="top";
            auto adj=clip("generated","adjust-time");
            adj.kind=LayerKind::adjustment;
            adj.effects=trackTime.tracks[0].effects;
            upper.clips.push_back(adj);
            overlay.tracks.insert(overlay.tracks.begin(),upper);
            uniform(compare(cpu,*gpu,overlay,Time(2,25),"adjustment prefix"),{0,255,255,255},"adjustment difference");
            upper.clips.clear(); upper.effects=adj.effects;
            overlay.tracks[0]=upper;
            overlay.tracks[1].folder=upper.id;
            uniform(compare(cpu,*gpu,overlay,Time(2,25),"folder prefix"),{0,255,255,255},"folder difference");
            auto history=value;
            history.snapshot=std::make_shared<int>(1);
            history.tracks[0].clips[0].effects={effect("reamier.feedback",{{"decay",.5}})};
            const auto before=gpu->diagnostics().gpu_frames;
            uniform(compare(cpu,*gpu,history,Time(2,25),"feedback direct"),{64,64,128,255},"feedback mix");
            const auto resumed=compare(cpu,*gpu,history,Time(4,25),"feedback after checkpoint");
            require(gpu->diagnostics().checkpoint_hits>0 && gpu->diagnostics().gpu_frames==before+2,
                    "GPU replay must resume a canonical checkpoint");
            history.snapshot=std::make_shared<int>(2);
            require(compare(cpu,*gpu,history,Time(4,25),"feedback cold seek").rgba==resumed.rgba,"GPU cold seek differs from resume");
            Renderer pair(options);
            Frame next;
            auto first=pair.render_pair(value,Time(0),Time(1,25),next);
            require(first.rgba==cpu.render(value,0).rgba,"paired first frame changed");
            uniform(next,{0,255,0,255},"paired frame order");
            require(next.width==16 && pair.diagnostics().gpu_submissions>=2,"paired execution missing");
            auto pressure=value;
            pressure.available_bytes=0;
            auto exact=pair.render_pair(pressure,Time(0),Time(1,25),next);
            require(exact.rgba==first.rgba && next.rgba.empty(),"RAM pressure must suppress speculative GPU frame");
            auto bad=value;
            auto later=clip("absent","absent");
            later.range={Time(1,25),Time(2,25)};
            auto missing=bad.media.front(); missing.id="absent"; missing.state=MediaState::missing;
            bad.media.push_back(missing);
            VideoTrack track; track.id="missing"; track.clips.push_back(later);
            bad.tracks.push_back(track);
            auto retained=pair.render_pair(bad,Time(0),Time(1,25),next);
            require(retained.rgba==first.rgba && next.rgba.empty(),"future failure broke current frame");
        }
        value.tracks[0].clips[0].mapping.source_origin = Time(1, 25);
        uniform(compare(cpu, *gpu, value, Time(1, 25), "source offset"), {0, 0, 255, 255}, "offset blue");
        value.tracks[0].clips[0].mapping.rate = Rational(2);
        uniform(compare(cpu, *gpu, value, Time(1, 25), "source rate"), {255, 255, 0, 255}, "rate yellow");
        value.tracks[0].clips[0].mapping = {};
        value.tracks[0].clips[0].mapping.loop_range = TimeRange{Time(0), Time(6, 25)};
        uniform(compare(cpu, *gpu, value, Time(7, 25), "source loop"), {0, 255, 0, 255}, "loop green");

        value = scene(root); value.media[0].logical_extent = TimeRange{Time(0), Time(1, 25)};
        uniform(compare(cpu, *gpu, value, Time(1, 2), "source-time gap"), {0, 0, 0, 0}, "gap");
        value.media[0].is_still_image = true;
        uniform(compare(cpu, *gpu, value, Time(1, 2), "still hold"), {255, 0, 0, 255}, "still");
        value.media[0].is_still_image = false;
        value.media[0].hold_last_frame_until = Time(1); value.media[0].normalized_frame_count = 1;
        uniform(compare(cpu, *gpu, value, Time(1, 2), "finite last hold"), {255, 0, 0, 255}, "last hold");
        value = scene(root); value.media[0].normalization_start = Time(1, 4);
        value.media[0].logical_extent = TimeRange{Time(1, 4), Time(1)}; value.media[0].hold_first_frame_before_start = true;
        uniform(compare(cpu, *gpu, value, Time(0), "leading hold"), {255, 0, 0, 255}, "first hold");

        value = scene(root); value.tracks[0].clips[0].source_id = "half-red";
        VideoTrack back; back.id = "back"; back.clips = {clip("blue", "blue-back")}; value.tracks.push_back(back);
        uniform(compare(cpu, *gpu, value, Time(1, 2), "source over alpha"), {128, 0, 127, 255}, "alpha over");
        value = scene(root); value.tracks[0].clips = {clip("red", "out"), clip("half-blue", "in")};
        Dissolve dissolve; dissolve.id = "dissolve"; dissolve.outgoing_participant_id = "out";
        dissolve.incoming_participant_id = "in"; dissolve.range = dissolve.phase_range = {Time(0), Time(1)};
        value.tracks[0].dissolves = {dissolve};
        uniform(compare(cpu, *gpu, value, Time(1, 2), "premultiplied dissolve"), {128, 0, 64, 192}, "half dissolve");
        auto third = clip("half-red", "third"); third.stack_order = 10; third.opacity = 0.3;
        value.tracks[0].clips.push_back(third); compare(cpu, *gpu, value, Time(1, 3), "dissolve and third layer");
        value.tracks[0].effects = {effect("reamier.transform", {{"translate_x", 0.25}, {"rotation_degrees", 17}}), effect("reamier.brightness", {{"gain", 1.7}})};
        value.tracks[0].opacity = 0.7; compare(cpu, *gpu, value, Time(1, 3), "track effects after composition");

        value = scene(root); value.width = 31; value.height = 19; value.tracks[0].clips[0].source_id = "pattern";
        for (auto fit : {FitMode::contain, FitMode::cover, FitMode::stretch, FitMode::original}) {
            value.tracks[0].clips[0].fit = fit; compare(cpu, *gpu, value, Time(0), "fit mode");
        }
        for (double rotation : {0.0, 30.0, 90.0, -15.0}) {
            value.tracks[0].clips[0].effects = {effect("reamier.transform", {{"translate_x", 0.25}, {"translate_y", -0.5},
                {"scale_x", 0.8}, {"scale_y", 1.3}, {"rotation_degrees", rotation}})};
            compare(cpu, *gpu, value, Time(0), "subpixel alpha edge and rotation");
        }
        const auto transform = effect("reamier.transform", {{"translate_x", 0.3}, {"rotation_degrees", 23}});
        const auto brightness = effect("reamier.brightness", {{"gain", 2.6}});
        value.tracks[0].clips[0].effects = {brightness, transform};
        const auto order_a = compare(cpu, *gpu, value, Time(0), "brightness before transform");
        value.tracks[0].clips[0].effects = {transform, brightness};
        const auto order_b = compare(cpu, *gpu, value, Time(0), "brightness after transform");
        require(order_a.rgba != order_b.rgba, "Effect-order fixture does not distinguish the operations");
        value.tracks[0].clips[0].fade_in = TimeRange{Time(0), Time(1)};
        compare(cpu, *gpu, value, Time(1, 4), "clip fade after effects");
        value.width = 128; value.height = 72; compare(cpu, *gpu, value, Time(1, 2), "resize larger");
        value.width = 17; value.height = 29; compare(cpu, *gpu, value, Time(1, 2), "resize portrait");

        // Device lifetimes must be independent.
        if (gpu->diagnostics().software_vulkan) {
            {
                Renderer automatic(RendererOptions{RenderBackend::automatic});
                compare(cpu, automatic, value, Time(1,3), "automatic same-frame software retry");
                const auto d = automatic.diagnostics();
                auto_software = d.active_backend=="vulkan-software" && d.software_vulkan &&
                    !d.hardware_accelerated && d.gpu_attempts==2 && !d.fallback_reason.empty();
                require(auto_software,"Automatic mode skipped software Vulkan");
                compare(cpu,automatic,value,Time(1,3),"reuse software instance");
                const auto reused=automatic.diagnostics();
                require(reused.gpu_attempts==2 && reused.gpu_frames==2 && reused.cpu_frames==0 &&
                        auto_cases==2,"Auto did not reuse the software device");
            }
            compare(cpu, *gpu, value, Time(1, 3), "surviving Vulkan device owner");
        }
        auto owned = compare(cpu, *gpu, value, Time(1, 3), "owned readback");
        const auto retained = owned.rgba;
        value = scene(root); value.tracks[0].clips[0].source_id = "blue";
        compare(cpu, *gpu, value, Time(0), "subsequent frame");
        require(owned.rgba == retained, "A subsequent render modified an owned frame");
        std::exception_ptr thread_error;
        std::thread caller([&] { try { compare(cpu, *gpu, value, Time(0), "different caller thread"); } catch (...) { thread_error = std::current_exception(); } });
        caller.join(); if (thread_error) std::rethrow_exception(thread_error);

        if (initial.gpu_frames > 0) {
            const auto before = gpu->diagnostics();
            value.tracks[0].clips[0].effects = {effect("unsupported.service", {})};
            bool effect_rejected = false;
            try { gpu->render(value, Time(0)); } catch (const RenderError& error) { effect_rejected = error.code() == RenderErrorCode::unsupported_effect; }
            require(effect_rejected, "Unsupported effect was hidden by GPU fallback");
            value.tracks[0].clips[0].effects.clear();
            value.media[1].path = (root / "missing-media.mkv").u8string();
            bool media_rejected = false;
            try { gpu->render(value, Time(0)); } catch (const RenderError& error) { media_rejected = error.code() == RenderErrorCode::missing_media; }
            require(media_rejected, "Missing media was hidden by GPU fallback");
            const auto after = gpu->diagnostics();
            require(after.gpu_frames == before.gpu_frames && after.cpu_frames == before.cpu_frames
                    && after.gpu_available && after.fallback_reason.empty(), "A media/effect error disabled a healthy GPU");
        }

        if (initial.gpu_frames > 0) {
            auto inactive=scene(root);
            auto later=clip("sequence","later");
            later.range={10,11};
            later.effects={effect("openfx.org.reamier.Missing",{})};
            inactive.tracks[0].clips.push_back(later);
            compare(cpu,*gpu,inactive,Time(0),"inactive OpenFX retains GPU");
            Renderer fault(options);
            value = scene(root); value.tracks[0].clips[0].source_id = "sequence";
            fault.render(value, Time(0));
            detail::inject_gpu_failure_for_testing(1);
            require(fault.render(value, Time(1, 25)).rgba == cpu.render(value, Time(1, 25)).rgba, "Partial GPU failure did not recompute the requested green frame");
            const auto failed = fault.diagnostics();
            require(failed.active_backend == "cpu" && failed.gpu_frames == 1 && failed.gpu_attempts == 1 && !failed.fallback_reason.empty(), "GPU failure diagnostic is incorrect");
            require(!failed.gpu_shared_device && !failed.gpu_timeline,"CPU fallback reported a stale device");
            fault.clear_cache();
            require(fault.render(value, Time(2, 25)).rgba == cpu.render(value, Time(2, 25)).rgba, "Latched CPU fallback returned a stale frame");
            require(fault.diagnostics().gpu_attempts == 1, "GPU failure retried without an explicit new renderer");
            fallback_verified = true;
            compare(cpu, *gpu, value, Time(2, 25), "surviving GPU after another context failed");
        } else {
            const auto before = gpu->diagnostics();
            require(!before.fallback_reason.empty() && before.gpu_attempts <= 1, "Unavailable GPU was not diagnosed");
            gpu->clear_cache(); compare(cpu, *gpu, value, Time(0), "latched initialization fallback", 0);
            require(gpu->diagnostics().gpu_attempts == before.gpu_attempts, "Initialization failure retried");
            fallback_verified = true;
        }
#ifdef REAMIER_EXR
        {
            auto hdr=scene(root);
            auto& media=hdr.media.front();
            media.exr_path=(root/"gpu_highlights.exr").string();
            media.is_still_image=true;
            {
                Imf::Rgba pixels[256];
                for(auto& pixel:pixels) pixel=Imf::Rgba(4.f,0.f,0.f,1.f);
                Imf::RgbaOutputFile file(media.exr_path.c_str(),16,16,Imf::WRITE_RGBA);
                file.setFrameBuffer(pixels,1,16);
                file.writePixels(16);
            }
            hdr.working[""]={4,2};
            hdr.tracks.front().clips.front().effects={effect("reamier.brightness",{{"gain",.125}})};
            uniform(compare(cpu,*gpu,hdr,0,"FP32 EXR"),{188,0,0,255},"EXR retains highlights");
            if(device=="software"){
                RendererOptions opts{RenderBackend::gpu,true}; opts.tile_rows=5;
                Renderer strips(opts); auto output=strips.render(hdr,0);
                uniform(output,{188,0,0,255},"strip EXR highlights");
                require(strips.diagnostics().gpu_tiles==4 && strips.diagnostics().gpu_uploads==1,"EXR reread for every strip");
            }
        }
#endif
        if (device=="software") {
            RendererOptions tileOptions{RenderBackend::gpu,true};
            tileOptions.software_only=true; tileOptions.tile_rows=5;
            Renderer tiled(tileOptions);
            auto patterned=scene(root); patterned.tracks.front().clips.front().source_id="pattern";
            auto ref=cpu.render(patterned,0);
            auto stripes=tiled.render(patterned,0);
            require(tiled.diagnostics().gpu_tiles==4 && tiled.diagnostics().software_vulkan,"software tile path not used");
            require(tiled.diagnostics().sample_hits==3,"repeat source samples decoded separately");
            require(tiled.diagnostics().gpu_uploads==1,"tile repeated the same host upload");
            auto capture=patterned;
            capture.working[""]={4,2};
            auto& hdrSource=capture.tracks.front().clips.front();
            hdrSource.kind=LayerKind::solid;
            hdrSource.rgb=0xff0000;
            hdrSource.effects={effect("reamier.brightness",{{"gain",4}})};
            int delivered=0;
            capture.capture=[&](std::vector<float> p){
                require(p.size()==1024 && p.front()==4.f && p.at(1020)==4.f,"strip capture clipped HDR");
                ++delivered;
            };
            auto before=tiled.diagnostics().gpu_frames;
            require(tiled.render(capture,0).rgba.empty() && delivered==1 &&
                    tiled.diagnostics().gpu_frames==before+1,"working capture must run on Vulkan");
            auto layers=patterned; VideoTrack over; over.id="top"; over.clips.push_back(clip("half-red","overlay"));
            layers.tracks.push_back(over);
            const auto jobs=tiled.diagnostics().gpu_decode_jobs;
            auto expected=cpu.render(layers,0); auto actual=tiled.render(layers,0);
            for(std::size_t i=0;i<expected.rgba.size();++i)
                require(std::abs(int(expected.rgba[i])-int(actual.rgba.at(i)))<=1,"two-source seam");
            require(tiled.diagnostics().gpu_decode_jobs>=jobs+2,"independent decoders must feed GPU worker");
            require(tiled.diagnostics().gpu_tiles==4 && tiled.diagnostics().gpu_uploads<=2,"alternating sources uploaded per strip");
            for(std::size_t i=0;i<ref.rgba.size();i++) require(std::abs(int(ref.rgba[i])-int(stripes.rgba.at(i)))<=1,"tile seam");
            patterned.tracks.front().clips.front().effects={effect("reamier.transform",{{"translate_y",3}})};
            patterned.tracks.front().clips.front().effects.push_back(effect("reamier.opacity",{{"value",.85}}));
            auto moved=tiled.render(patterned,0);
            require(tiled.diagnostics().gpu_fused>=4,"affine ROI did not fuse its point stage");
            auto full=cpu.render(patterned,0);
            require(tiled.diagnostics().gpu_tiles==4,"affine ROI skipped");
            for(std::size_t i=0;i<full.rgba.size();++i) require(std::abs(int(full.rgba[i])-int(moved.rgba.at(i)))<=1,"affine stripe seam");
            patterned.tracks.front().clips.front().effects.front().parameters["rotation_degrees"]=11;
            moved=tiled.render(patterned,0); full=cpu.render(patterned,0);
            for(std::size_t i=0;i<full.rgba.size();++i) require(std::abs(int(full.rgba[i])-int(moved.rgba.at(i)))<=1,"rotation seam");
            auto wide=scene(root); wide.width=8192; wide.height=9;
            auto& solidLayer=wide.tracks.front().clips.front();
            solidLayer.kind=LayerKind::solid; solidLayer.rgb=0x336699;
            uniform(tiled.render(wide,0),{51,102,153,255},"wide strip output");
            require(tiled.diagnostics().gpu_tiles==2,"wide frame not split");
            RendererOptions low=tileOptions; low.tile_rows=0; low.buffer_limit=6500;
            Renderer bounded(low);
            patterned.tracks.front().clips.front().effects.clear();
            const auto reduced=bounded.render(patterned,0);
            const auto memory=bounded.diagnostics();
            require(memory.gpu_retries>0 && memory.gpu_peak_bytes<=6500 && memory.gpu_frames==1,"budget retry failed");
            require(reduced.rgba==stripes.rgba,"budget retry changed output");
        }
#ifdef REAMIER_OCIO_GPU
        if(initial.gpu_frames) {
            auto view=scene(root);
            view.working[""]={4,4};
            view.ocio_config=(root/"test.ocio").string();
            view.ocio_display="sRGB";
            view.ocio_view="Test";
            std::ofstream(view.ocio_config) << R"(ocio_profile_version: 2
roles:
  default: ACEScg
  scene_linear: ACEScg
displays:
  sRGB:
    - !<View> {name: Test, colorspace: output}
colorspaces:
  - !<ColorSpace>
    name: ACEScg
    bitdepth: 32f
    isdata: false
  - !<ColorSpace>
    name: output
    bitdepth: 32f
    isdata: false
    from_scene_reference: !<MatrixTransform> {matrix: [0.5,0,0,0,0,0.5,0,0,0,0,0.5,0,0,0,0,1]}
)";
            compare(cpu,*gpu,view,0,"OCIO GPU view");
            require(gpu->diagnostics().gpu_views==1,"OCIO silently used CPU");
            view.ocio_config=(root/"cube.ocio").string();
            std::ofstream(root/"view.cube") << "LUT_3D_SIZE 2\n0 0 0\n0 1 0\n1 0 0\n1 1 0\n0 0 1\n0 1 1\n1 0 1\n1 1 1\n";
            std::ofstream(view.ocio_config) << R"(ocio_profile_version: 2
search_path: .
roles:
  default: ACEScg
  scene_linear: ACEScg
displays:
  sRGB:
    - !<View> {name: Test, colorspace: output}
colorspaces:
  - !<ColorSpace>
    name: ACEScg
    bitdepth: 32f
    isdata: false
  - !<ColorSpace>
    name: output
    bitdepth: 32f
    isdata: false
    from_scene_reference: !<FileTransform> {src: view.cube, interpolation: linear}
)";
            view.tracks.front().clips.front().source_id="pattern";
            compare(cpu,*gpu,view,0,"OCIO trilinear 3D LUT");
            require(gpu->diagnostics().gpu_views==1,"LUT ran on CPU");
            compare(cpu,*gpu,view,0,"cached OCIO pipeline");
            require(gpu->diagnostics().gpu_views==1,"LUT cache missed GPU path");
            std::ofstream(root/"ramp.cube") << "LUT_1D_SIZE 3\n0 0 0\n0.25 0.5 0.7\n1 1 1\n";
            std::ifstream previous(view.ocio_config);
            std::string config((std::istreambuf_iterator<char>(previous)),{});
            config.resize(config.find("    from_scene_reference:"));
            view.ocio_config=(root/"compound.ocio").string();
            std::ofstream(view.ocio_config)<<config<<R"(    from_scene_reference: !<GroupTransform>
      children:
        - !<FileTransform> {src: ramp.cube, interpolation: linear}
        - !<FileTransform> {src: view.cube, interpolation: linear}
        - !<FileTransform> {src: ramp.cube, interpolation: linear}
)";
            compare(cpu,*gpu,view,0,"compound OCIO textures");
            require(gpu->diagnostics().gpu_views==1,"compound LUT ran on CPU");
        }
#endif
        // Bank reuse must survive more than two full command buffers.
        if(initial.gpu_frames){
            auto chain=scene(root);
            for(int i=0;i<544;++i){
                auto gain=effect("reamier.brightness",{{"gain",1.0}});
                gain.id="chain"+std::to_string(i);
                chain.tracks.front().clips.front().effects.push_back(gain);
            }
            compare(cpu,*gpu,chain,0,"descriptor bank rotation");
            require(gpu->diagnostics().gpu_submissions>=3,"command banks did not rotate");
        }
        if(initial.gpu_frames){
            {
                auto layers=scene(root);
                VideoTrack background;
                background.id="back";
                background.clips={clip("blue","background")};
                layers.tracks.push_back(background);
                auto& top=layers.tracks[0].clips[0];
                auto& bottom=layers.tracks[1].clips[0];
                top.kind=bottom.kind=LayerKind::solid;
                top.rgb=0xcc3300;
                bottom.rgb=0x3366ff;
                top.merge=Merge::multiply;
                uniform(compare(cpu,*gpu,layers,0,"multiply across tracks"),{41,20,0,255},"multiply");
                layers.tracks[0].opacity=.5;
                uniform(compare(cpu,*gpu,layers,0,"fused multiply"),{46,61,128,255},"opacity then multiply");
                bottom.opacity=.75;
                for(auto name:merge_names) {
                    top.merge=parse_merge(name).value();
                    compare(cpu,*gpu,layers,0,std::string("merge ")+name);
                }
                layers.tracks[0].opacity=1;
                top.merge=Merge::from;
                top.stack_order=1;
                bottom.opacity=1;
                layers.tracks[0].clips.push_back(bottom);
                layers.tracks.pop_back();
                uniform(compare(cpu,*gpu,layers,0,"same track"),{0,51,255,255},"from");
            }
            // Do not perturb the existing parity counters or warm its cache.
            // This independent oracle checks all new effects on odd strips.
            auto pointOptions=options;
            pointOptions.tile_rows=4;
            pointOptions.software_only=device=="software";
            Renderer pointRenderer(pointOptions);
            checks+=point_fixture::check(pointRenderer,true);
            pointOptions.tile_rows=3;
            Renderer spatialRenderer(pointOptions);
            checks+=spatial_fixture::check(spatialRenderer,true,4);
        }
        const auto completed = gpu->diagnostics();
        if (device != "optional")
            require(completed.gpu_frames == static_cast<std::uint64_t>(cases) && completed.cpu_frames == 0
                    && completed.gpu_available && completed.fallback_reason.empty(),
                    "Some parity cases silently used CPU fallback instead of the required shader path");
        require(cpu.diagnostics().gpu_attempts == 0 && cpu.diagnostics().gpu_frames == 0,
                "The reference renderer unexpectedly attempted GPU execution");
        report(diagnostics_path, completed, true, "", fallback_verified, auto_software);
        std::cout << cases << " composition cases; " << checks << " checks; maximum CPU/Vulkan byte difference " << maximum_error
                  << "; backend=" << gpu->diagnostics().active_backend << "; renderer=" << gpu->diagnostics().vk_renderer << '\n';
        return 0;
    } catch (const std::exception& error) {
        report(diagnostics_path, gpu ? gpu->diagnostics() : RendererDiagnostics{}, false, error.what(), fallback_verified, auto_software);
        std::cerr << error.what() << '\n'; return 1;
    }
}

