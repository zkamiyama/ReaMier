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
        // Require two real planned dispatches, not just matching pixels from
        // an unchanged 2D kernel. Unsharp must stay one dispatch.
        for(const auto* name:{"reamier.box_blur","reamier.gaussian_blur","reamier.unsharp_mask"}) {
            std::vector<Constants> passes;
            auto effect=point_fixture::effect(name);
            plan_effects({effect},1,false,[&](Constants k){passes.push_back(k);},
                         [](const Effect&){throw std::runtime_error("unexpected external filter");});
            const bool two=effect.service!="reamier.unsharp_mask";
            if(passes.size()!=(two?2u:1u) ||
                passes[0].bounds[2]!=(two?1:0) ||
                (two && passes[1].bounds[2]!=2))
                throw std::runtime_error("Expected horizontal then vertical for Box/Gaussian only");
        }
        {
            std::vector<Constants> passes;
            auto fx=point_fixture::effect("reamier.box_blur",{{"radius_x",0},{"radius_y",2}});
            plan_effects({fx},1,false,[&](Constants k){passes.push_back(k);},
                         [](const Effect&){throw std::runtime_error("unexpected external filter");});
            if(passes.size()!=1 || passes[0].bounds[2]!=2)
                throw std::runtime_error("A zero horizontal radius should keep only the final write");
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
        k.bounds[1]=1; k.bounds[2]=1; k.formats[3]=4;
        Pixels same{{.125f,.25f,.5f,.5f}};
        bool refused=false;
        try { cpu_dispatch(k,same,same); }
        catch(const std::invalid_argument&) { refused=true; }
        if(!refused) throw std::runtime_error("Sampling accepted a mutable source alias");
        ++checks;
        Pixels other(1);
        k.bounds[2]=0;
        refused=false;
        try { cpu_dispatch(k,other,same); }
        catch(const std::invalid_argument&) { refused=true; }
        if(!refused) throw std::runtime_error("Separable blur accepted an unscoped spatial pass");
        ++checks;
        std::cout<<"Spatial effects: "<<checks<<" pixel/contract checks"
                 <<(vulkan?" with software Vulkan whole frames and 3-row strips":" on Slang CPU")<<"\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
