// SPDX-License-Identifier: GPL-3.0-or-later
#include "spatial_effects.hpp"
#include "kernel_plan.hpp"
#include "slang_cpu.hpp"
#include <iostream>
#include <string_view>

int main(int argc,char** argv) {
    using namespace reamier;
    using namespace reamier::detail;
    try {
        const bool vulkan=argc==2 && std::string_view(argv[1])=="--software-vulkan";
        if(argc>1 && !vulkan) return 2;
        RendererOptions options;
        if(vulkan) {
            options.backend=RenderBackend::gpu;
            options.allow_software_vulkan=true;
            options.software_only=true;
        }
        Renderer renderer(options);
        int checks=spatial_fixture::check(renderer,vulkan,vulkan?1:0);
        if(vulkan) {
            options.tile_rows=3;
            Renderer tiled(options);
            checks+=spatial_fixture::check(tiled,true,4);
        }
        auto fx=point_fixture::effect("reamier.box_blur");
        auto k=standalone_point(fx,*point_effect(fx.service));
        k.canvas[0]=k.canvas[1]=1;
        k.bounds[1]=1; k.formats[3]=4;
        Pixels same{{.125f,.25f,.5f,.5f}};
        bool refused=false;
        try { cpu_dispatch(k,same,same); }
        catch(const std::invalid_argument&) { refused=true; }
        if(!refused) throw std::runtime_error("Sampling accepted a mutable source alias");
        ++checks;
        std::cout<<"Spatial effects: "<<checks<<" pixel/contract checks"
                 <<(vulkan?" with software Vulkan whole frames and 3-row strips":" on Slang CPU")<<"\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
