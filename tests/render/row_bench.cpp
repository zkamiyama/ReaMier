// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_effects.hpp"
#include "../../src/render/cpu_rows.hpp"
#include <chrono>
#include <iostream>
using namespace reamier;
#include <sys/resource.h>
#include <fstream>
#include <ctime>
int main(int argc,char** argv) {
    if(argc!=6) return 2;
    int W=std::stoi(argv[1]), H=W*9/16, blur=std::stoi(argv[2]);
    bool vk=std::stoi(argv[3]);
    int lanes=std::stoi(argv[4]);
    if(lanes!=int(detail::cpu_lanes())) return 3;
    using namespace point_fixture;
    using Clock=std::chrono::steady_clock;
    RendererOptions o;
    if(vk) {
        o.backend=RenderBackend::gpu;
        o.allow_software_vulkan=o.software_only=true;
    }
    Renderer renderer(o);
    {
        auto s=source();
        s.width=W; s.height=H;
        auto& c=s.tracks.front().clips.front();
        c.kind=LayerKind::composition;
        c.source_id="pattern";
        c.composition_length=1;
        auto data=std::make_shared<std::vector<float>>(W*H*4);
        for(int y=0;y<H;++y) for(int x=0;x<W;++x) {
            auto p=data->data()+4*(W*y+x);
            p[0]=(x%251)/512.f; p[1]=(y%239)/512.f;
            p[2]=((x+y)%233)/512.f; p[3]=1.f;
        }
        s.float_baked=[data,W,H](const Clip&,Time,int& w,int& h) {
            w=W; h=H; return *data;
        };
        auto& fx=s.tracks.front().effects;
        fx={effect("reamier.exposure",{{"ev",1}}),effect("reamier.invert")};
        if(blur) fx.push_back(effect("reamier.gaussian_blur",{{"radius",4},{"sigma",2}}));
        if(blur==2) {
            fx.push_back(effect("reamier.saturation",{{"amount",.7}}));
            fx.push_back(effect("reamier.contrast",{{"amount",1.1}}));
            fx.push_back(effect("reamier.rgb_gain",{{"red",.9},{"blue",1.1}}));
            fx.push_back(effect("reamier.box_blur",{{"radius_x",3},{"radius_y",2},{"edges",1}}));
            fx.push_back(effect("reamier.hue_rotate",{{"angle",35}}));
            fx.push_back(effect("reamier.sobel_edges",{{"strength",1.3},{"mix",.6},{"edges",1}}));
            fx.push_back(effect("reamier.invert",{{"mix",.4}}));
        }
        for(std::size_t i=0;i<fx.size();++i) fx[i].id="fx-"+std::to_string(i);
        std::vector<double> times;
        double cpu=0,total=0,cold=0;
        for(int i=-2;i<5;++i) {
            auto before=renderer.diagnostics().gpu_frames;
            auto t=std::clock();
            auto start=Clock::now();
            auto pixels=capture(renderer,s);
            double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            double used=(std::clock()-t)*1000./CLOCKS_PER_SEC;
            if(renderer.diagnostics().gpu_frames!=before+vk || (vk && !renderer.diagnostics().software_vulkan))
                throw std::runtime_error("wrong backend");
            if(i==-2) cold=ms;
            if(i>=0) {times.push_back(ms);cpu+=used;total+=ms;}
            if(i==4) {
                std::ofstream out(argv[5],std::ios::binary);
                out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()*sizeof(float));
                out.close();
                if(!out) return 4;
            }
        }
        rusage usage{};
        getrusage(RUSAGE_SELF,&usage);
        std::sort(times.begin(),times.end());
        std::cout<<"RESULT "<<W<<" "<<blur<<" "<<lanes<<" "<<(vk?"lvp":"cpu")<<" "<<times[2]<<" "<<usage.ru_maxrss/1024.<<" "<<cpu/total<<" "<<cold<<" "<<times.front()<<" "<<times.back()<<std::endl;
    }
}
