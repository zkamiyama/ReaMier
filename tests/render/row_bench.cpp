// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_effects.hpp"
#include "../../src/render/cpu_rows.hpp"
#include <chrono>
#include <iostream>
using namespace reamier;
int main() {
    using namespace point_fixture;
    using Clock=std::chrono::steady_clock;
    Renderer cpu;
    RendererOptions o;
    o.backend=RenderBackend::gpu;
    o.allow_software_vulkan=o.software_only=true;
    Renderer vk(o);
    for(int blur:{0,1}) {
        auto s=source();
        s.width=1280; s.height=720;
        auto& c=s.tracks.front().clips.front();
        c.kind=LayerKind::composition;
        c.source_id="pattern";
        c.composition_length=1;
        auto data=std::make_shared<std::vector<float>>(1280*720*4);
        for(int y=0;y<720;++y) for(int x=0;x<1280;++x) {
            auto p=data->data()+4*(1280*y+x);
            p[0]=(x%251)/512.f; p[1]=(y%239)/512.f;
            p[2]=((x+y)%233)/512.f; p[3]=1.f;
        }
        s.float_baked=[data](const Clip&,Time,int& w,int& h) {
            w=1280; h=720; return *data;
        };
        auto& fx=s.tracks.front().effects;
        fx={effect("reamier.exposure",{{"ev",1}}),effect("reamier.invert")};
        if(blur) fx.push_back(effect("reamier.gaussian_blur",{{"radius",4},{"sigma",2}}));
        std::vector<float> ref;
        std::array<std::vector<double>,3> times;
        for(int round=0;round<9;++round) for(int i=0;i<3;++i) {
            int mode=(i+round)%3;
            if(mode==0) setenv("REAMIER_CPU_THREADS","1",1);
            else unsetenv("REAMIER_CPU_THREADS");
            auto& renderer=mode==2?vk:cpu;
            auto before=renderer.diagnostics().gpu_frames;
            auto start=Clock::now();
            auto pixels=capture(renderer,s);
            double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            if(renderer.diagnostics().gpu_frames!=before+(mode==2)) throw std::runtime_error("backend mismatch");
            if(ref.empty()) ref=pixels;
            for(std::size_t j=0;j<ref.size();++j)
                if(!std::isfinite(pixels[j]) || std::abs(ref[j]-pixels[j])>(mode==2?0.00004f:0.f))
                    throw std::runtime_error("render mismatch");
            if(round>=2) times[mode].push_back(ms);
        }
        std::cout<<"ROWBENCH 720p "<<(blur?"point+gaussian":"point")<<" lanes="<<detail::cpu_lanes();
        for(auto& t:times) {
            std::sort(t.begin(),t.end());
            std::cout<<" "<<t[3];
        }
        std::cout<<" ms (serial parallel lavapipe)"<<std::endl;
    }
}
