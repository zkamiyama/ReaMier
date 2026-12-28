// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/renderer.hpp"
#include "reamier/viewer_perf.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace reamier;
namespace {
Scene make_scene(int width,int height,int layers,const char* source,int n) {
    Scene scene;scene.width=width;scene.height=height;scene.frame_rate=30;
    scene.working[""]={4,2};
    for(int i=0;i<layers;++i) {
        VideoTrack track;track.id="track-"+std::to_string(i);
        Clip clip;clip.id="clip-"+std::to_string(i);clip.take_id=clip.id;clip.participant_id=clip.id;
        clip.range={0,Time(n+4,30)};
        clip.kind=LayerKind::solid;
        clip.rgb=i==0?0xff0000:i==1?0x008f00:0x0038ff;
        clip.opacity=i==0?1.:.35;
        if(i<2 && source) {
            MediaAsset media;media.id="fixture-"+std::to_string(i);media.path=source;
            media.width=width;media.height=height;media.frame_rate=30;media.video_stream_index=0;
            clip.kind=LayerKind::media;clip.source_id=media.id;
            scene.media.push_back(std::move(media));
        }
        track.clips.push_back(std::move(clip));scene.tracks.push_back(std::move(track));
    }
    return scene;
}
double percentile(std::vector<double> data,double p) {
    std::sort(data.begin(),data.end());
    return data[std::min(data.size()-1,std::size_t(std::ceil(p*data.size())-1))];
}
double ms(perf::Nanoseconds n){return double(n)/1e6;}
void run(int w,int h,int layers,int frames,RendererOptions options,const char* source) {
    const auto scene=make_scene(w,h,layers,source,frames);
    Renderer reference(options);
    const auto untraced=reference.render(scene,0);
    if(options.backend==RenderBackend::gpu && reference.diagnostics().gpu_frames!=1)
        throw std::runtime_error("Untraced control fell back to CPU: "+reference.diagnostics().fallback_reason);
    if(untraced.rgba.size()!=std::size_t(w)*h*4 || untraced.rgba[3]!=255 ||
       (!source && layers==1 && (untraced.rgba[0]!=255 || untraced.rgba[1] || untraced.rgba[2])))
        throw std::runtime_error("Unexpected benchmark oracle pixels");
    auto start=perf::ns();Renderer traced(options);
    const double init=ms(perf::elapsed(start,perf::ns()));
    std::vector<double> steady;
    std::array<std::vector<double>,perf::stage_names.size()> phases;
    double first=0;perf::Values cold{};
    for(int n=0;n<=frames;++n) {
        perf::Sample measured;
        double time; Frame out;
        {
            perf::Binding binding(&measured);
            start=perf::ns();
            out=traced.render(scene,Time(n,30));
            time=ms(perf::elapsed(start,perf::ns()));
        }
        if(out.rgba.size()!=std::size_t(w)*h*4 || out.rgba[3]!=255)
            throw std::runtime_error("Renderer lost the opaque fixture");
        if(options.backend==RenderBackend::gpu && traced.diagnostics().gpu_frames!=std::uint64_t(n+1))
            throw std::runtime_error("Benchmark fell back to CPU: "+traced.diagnostics().fallback_reason);
        const auto phases_now=measured.read();
        if(n==0){
            if(out.rgba!=untraced.rgba) throw std::runtime_error("Trace changed decoded pixels");
            first=time;cold=phases_now;
        }else{
            steady.push_back(time);
            if(!phases_now[unsigned(options.backend==RenderBackend::cpu ? perf::Stage::compose_cpu :
                perf::Stage::compose_gpu_host)].count)
                throw std::runtime_error("No actual compositor timing was attributed");
            if(source && phases_now[unsigned(perf::Stage::source_pull_mlt)].count<std::uint64_t(std::min(2,layers)))
                throw std::runtime_error("Missing MLT frame pull on changing timeline position");
            for(std::size_t j=0;j<phases_now.size();++j) if(phases_now[j].count)
                phases[j].push_back(ms(phases_now[j].wall_ns));
        }
    }
    std::cout<<w<<'x'<<h<<" @ 30 fps target; layers="<<layers<<"; source="<<(source?"prepared FFV1":"generated solids")
             <<"; backend="<<traced.diagnostics().active_backend<<"; first_ms="<<first<<"; setup_ms="<<init
             <<"; warm_n="<<steady.size()<<"; p50_ms="<<percentile(steady,.50)<<"; p95_ms="<<percentile(steady,.95)
             <<"; p99_ms="<<percentile(steady,.99)<<"; traced/untraced frame zero byte-identical\n";
    for(std::size_t i=0;i<perf::stage_names.size();++i) {
        if(!cold[i].count && phases[i].empty()) continue;
        std::cout<<"  "<<perf::stage_names[i]<<" first_count="<<cold[i].count
                 <<" first_wall_ms="<<ms(cold[i].wall_ns)<<" warm_observations="<<phases[i].size();
        if(!phases[i].empty()) std::cout<<" warm_p50_wall_ms="<<percentile(phases[i],.50)
            <<" warm_p95_wall_ms="<<percentile(phases[i],.95);
        std::cout<<'\n';
    }
}
}
int main(int argc,char** argv){
    try {
        const std::string_view mode=argc>1?argv[1]:"--baseline";
        const int frames=argc>2?std::stoi(argv[2]):30;
        if(frames<1 || frames>300) throw std::runtime_error("Use 1 to 300 measured frames");
        RendererOptions options;
        if(mode=="--software-vulkan") {
            options.backend=RenderBackend::gpu;options.software_only=true;options.allow_software_vulkan=true;
        }
        std::cout<<std::fixed<<std::setprecision(3);
        if(mode=="--smoke") run(96,64,3,2,options,nullptr);
        else if(mode=="--baseline" || mode=="--software-vulkan") {
            run(1280,720,1,frames,options,argc>3?argv[3]:nullptr);
            run(3840,2160,1,frames,options,argc>4?argv[4]:nullptr);
            run(1280,720,3,frames,options,argc>3?argv[3]:nullptr);
        } else throw std::runtime_error("Use --baseline | --software-vulkan [warm frames] [720p FFV1] [4K FFV1]");
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
