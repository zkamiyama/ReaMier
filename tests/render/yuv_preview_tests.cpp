// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/original_media.hpp"
#include "gpu_compositor.hpp"
#include "yuv420_sample.hpp"
#ifdef _WIN32
#include "windows_runtime.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>

namespace fs=std::filesystem;
using namespace reamier;
using namespace reamier::detail;

void require(bool ok,const char* what) { if(!ok) throw std::runtime_error(what); }
std::vector<float> capture(Renderer& renderer,Scene scene,Time time={}) {
    std::vector<float> out;
    scene.capture=[&](std::vector<float> pixels){out=std::move(pixels);};
    renderer.render(scene,time);
    require(out.size()==std::size_t(scene.width)*scene.height*4,"Missing exact working buffer");
    return out;
}
Scene sample_scene(MediaAsset asset,bool compact) {
    Scene scene;
    scene.width=compact?96:asset.width; scene.height=compact?64:asset.height;
    scene.frame_rate=24; scene.preview_history=true;
    asset.id="yuv-fixture";
    Clip clip; clip.id=clip.take_id=clip.participant_id="subject";
    clip.kind=LayerKind::media;clip.range={0,Time(1,12)};clip.source_id=asset.id;
    clip.fit=FitMode::stretch;
    VideoTrack track;track.id="video";track.clips={clip};
    scene.media={std::move(asset)}; scene.tracks={std::move(track)};
    return scene;
}
int parity(const std::vector<float>& a,const std::vector<float>& b,int width,const char* name,int bound) {
    int maximum=0;std::size_t at=0;
    for(std::size_t i=0;i<a.size();++i) {
        const int diff=int(std::lround(std::abs(a[i]-b[i])*255));
        if(i%4==3 && (a[i]!=1.f || b[i]!=1.f)) throw std::runtime_error("Opaque alpha changed");
        if(diff>maximum){maximum=diff;at=i;}
    }
    std::cout<<name<<" max="<<maximum<<" at "<<(at/4)%width<<','<<at/4/width<<" channel="<<at%4<<" CPU="
             <<std::lround(255*a[at])<<" GPU="<<std::lround(255*b[at])<<'\n';
    require(maximum<=bound,"Native YUV preview exceeded the color parity bound");
    return maximum;
}
void parity_scene(const fs::path& root,RendererOptions opts) {
    Renderer cpu;
    auto normal=opts;normal.viewer_original_yuv=false;
    Renderer reference(normal),gpu(opts);
    for(const char* label:{"small-709-limited","small-709-full","small-601-limited","small-601-full","small-64-chroma",
                 "nv12","nv12-left-fallback","odd-fallback","left-fallback","unaligned-fallback","rotated-fallback","hd","uhd"}) {
        const std::string name=label;
        const bool matroska=name.find("nv12")==0 || name=="odd-fallback";
        const auto asset=original::inspect((root/(name+(matroska?".mkv":".mp4"))).u8string()).asset;
        // Retain an experiment sample after native decoder eviction and advance.
        std::shared_ptr<const DecodedFrame> native;
        std::uint8_t first=0;
        {
            original::Reader reader(asset);
            native=reader.sample(Time(0),{},original::PixelRoute::viewer_yuv);
            if(native && native->yuv420) first=native->yuv420->data[0][0];
            const auto second=reader.sample(Time(1,20),{},original::PixelRoute::viewer_yuv);
            require(native && second && native->sample_token!=second->sample_token,"PTS/sample identity did not advance");
        }
        const bool eligible=name.find("fallback")==std::string::npos;
        require(bool(native->yuv420)==eligible, label);
        if(eligible) {
            require(native->rgba.empty() && native->yuv420->owner && native->yuv420->data[0][0]==first, "Native lifetime or source byte mismatch");
        }
        auto scene=sample_scene(asset,asset.width>64);
        const auto base_start=reference.diagnostics(), gpu_start=gpu.diagnostics();
        const auto area=std::uint64_t(asset.width)*asset.height;
        for(int frame:{0,1}) {
            const Time time(frame,20);
            auto a=capture(cpu,scene,time);
            auto c=capture(reference,scene,time);
            auto b=capture(gpu,scene,time);
            const auto base=reference.diagnostics(), diag=gpu.diagnostics();
            std::cout<<name<<" frame="<<frame<<" baseline="<<base.active_backend<<":"<<base.fallback_reason
                     <<" exp="<<diag.active_backend<<":"<<diag.fallback_reason<<" attempts="<<diag.gpu_attempts
                     <<" uploads="<<diag.gpu_uploads<<" captures="<<diag.gpu_frames<<'\n';
            require(base.gpu_frames-base_start.gpu_frames==std::uint64_t(frame+1) &&
                diag.gpu_frames-gpu_start.gpu_frames==std::uint64_t(frame+1) &&
                base.software_vulkan && diag.software_vulkan && !base.cpu_frames && !diag.cpu_frames &&
                diag.gpu_attempts==1 && diag.fallback_reason.empty(), "Parity did not exercise two retained real Vulkan paths");
            require(base.gpu_rgba_upload_bytes==4*area && base.original_swscale_frames-base_start.original_swscale_frames==std::uint64_t(frame+1),
                "Baseline did not convert/upload the demanded original RGBA sample");
            parity(a,c,scene.width,"CPU / reference Vulkan",1);
            if(eligible) {
                require(diag.gpu_yuv_upload_bytes==3*area/2 && diag.gpu_original_yuv_uploads==1 &&
                    !diag.gpu_rgba_upload_bytes && diag.original_swscale_frames==gpu_start.original_swscale_frames,"Native upload bytes or swscale census wrong");
                parity(c,b,scene.width,label,4);
                if(area>4096) std::cout<<label<<" actual uploaded host payload "<<base.gpu_rgba_upload_bytes
                     <<" -> "<<diag.gpu_yuv_upload_bytes<<" bytes (not a throughput result)\n";
            } else {
                require(!diag.gpu_yuv_upload_bytes && diag.gpu_rgba_upload_bytes==4*area &&
                    diag.original_swscale_frames-gpu_start.original_swscale_frames==std::uint64_t(frame+1) && c==b, "Ineligible source did not keep unchanged RGBA");
            }
        }
        if(name=="small-709-full"){
            Renderer gpu_fails(opts), ordinary(opts);
            inject_gpu_failure_for_testing(1);
            const auto failure=capture(gpu_fails,scene);
            inject_gpu_failure_for_testing(-1);
            require(failure==capture(cpu,scene) && gpu_fails.diagnostics().cpu_frames==1 &&
                gpu_fails.diagnostics().original_swscale_frames==1, "GPU failure must fall back to the original CPU bytes");
            bool delivered=false;
            require(gpu.present(scene,Time(0),[&](const auto& surface,int w,int h){
                delivered=surface.buffer && w==scene.width && h==scene.height;
            }) && delivered && gpu.diagnostics().gpu_original_yuv_uploads==1,
                "Direct Viewer surface callback did not receive YUV-produced frame");
            const auto no_preview=ordinary.render(scene,Time(0));
            require(!no_preview.rgba.empty() && !ordinary.diagnostics().gpu_original_yuv_uploads &&
                ordinary.diagnostics().original_swscale_frames==1, "Non-Viewer output selected the experiment");
        }
    }
}
int main(int argc,char** argv) {
    try {
        require(argc>=3,"Needs fixtures and device policy");
#ifdef _WIN32
        require(argc==4,"Needs the validated Windows AV runtime prefix");
        host::WindowsRuntime runtime(argv[3]);
        original::set_resolver([&](const char* lib,const char* sym){return runtime.ffmpeg_symbol(lib,sym);});
#endif
        RendererOptions opts;opts.backend=RenderBackend::gpu;opts.software_only=true;opts.viewer_surface=true;
        opts.viewer_original_yuv=true;opts.workers=0;
        {
            GpuCompositor probe(true,true,0,RendererLimits::max_working_buffer_bytes,true);
            if(!probe.info().available && std::string_view(argv[2])=="optional") {
                std::cout<<"Software Vulkan unavailable: "<<probe.info().error<<'\n';return 0;
            }
            require(probe.info().available,"Required software Vulkan Viewer device missing");
        }
        parity_scene(fs::u8path(argv[1]),opts);
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"YUV Preview: "<<e.what()<<'\n';return 1;
    }
}
