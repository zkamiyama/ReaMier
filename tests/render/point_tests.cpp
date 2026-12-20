// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_effects.hpp"
#include "kernel_plan.hpp"
#include "slang_cpu.hpp"
#include <iostream>
#include <string_view>

int main(int argc,char** argv) {
    try {
        using namespace reamier;
        using namespace reamier::detail;
        const bool vulkan=argc==2 && std::string_view(argv[1])=="--software-vulkan";
        if(argc>1 && !vulkan) return 2;
        RendererOptions options;
        if(vulkan) {
            options.backend=RenderBackend::gpu;
            options.allow_software_vulkan=true;
            options.software_only=true;
            options.tile_rows=4;
        }
        Renderer renderer(options);
        int checks=point_fixture::check(renderer,vulkan);
        // Exercise exactly the stand-alone shader at alpha 0 even though the
        // scene import/working transfer may canonicalize transparent input.
        auto fx=point_fixture::effect("reamier.invert");
        auto k=standalone_point(fx,*point_effect(fx.service));
        k.canvas[0]=2; k.canvas[1]=1; k.formats[3]=4;
        k.in_space=2;
        Pixels p{{.25f,.125f,.0625f,0.f},{.125f,.25f,.5f,.5f}};
        cpu_dispatch(k,p,p);
        if(p[0].x!=.25f || p[0].y!=.125f || p[0].z!=.0625f || p[0].w!=0.f ||
           p[1].x!=.375f || p[1].y!=.25f || p[1].z!=0.f || p[1].w!=.5f)
            throw std::runtime_error("Point pass broke premultiplication or hidden emissive RGB");
        checks+=8;
        std::cout<<"Standalone point effects: "<<checks<<" channel/contract checks"
                 <<(vulkan?" with required software Vulkan strips":" on the Slang CPU renderer")<<"\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
