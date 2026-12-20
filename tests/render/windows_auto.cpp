// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_effects.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>

static std::vector<std::string> environment() {
    std::vector<std::string> result;
    for(auto k:{"VK_DRIVER_FILES","VK_ICD_FILENAMES","VK_ADD_DRIVER_FILES","VK_LAYER_PATH","LP_NUM_THREADS","PATH"}) {
        auto v=std::getenv(k);
        result.emplace_back(v?v:"<unset>");
    }
    return result;
}
static unsigned otherInstance() {
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance instance{};
    if(vkCreateInstance(&info,nullptr,&instance)!=VK_SUCCESS) return 0;
    uint32_t n=0;
    vkEnumeratePhysicalDevices(instance,&n,nullptr);
    vkDestroyInstance(instance,nullptr);
    return n;
}
int main(int argc,char** argv) {
    using namespace reamier;
    if(argc!=2) return 2;
    const bool installed=std::string(argv[1])=="installed";
    const auto env=environment();
    const auto count=otherInstance();
    Renderer cpu;
    Renderer automatic(RendererOptions{RenderBackend::automatic});
    auto scene=point_fixture::source();
    scene.tracks.front().effects={point_fixture::effect("reamier.invert")};
    for(auto rgb:{0x804020,0x223344}) {
        scene.tracks.front().clips.front().rgb=rgb;
        auto reference=point_fixture::capture(cpu,scene);
        auto got=point_fixture::capture(automatic,scene);
        auto d=automatic.diagnostics();
        std::cout<<d.active_backend<<" "<<d.vk_renderer<<" attempts="<<d.gpu_attempts<<" "<<d.fallback_reason<<std::endl;
        if(d.gpu_attempts!=2 || d.hardware_accelerated || d.software_vulkan!=installed ||
           d.active_backend!=(installed?"vulkan-software":"cpu") || d.fallback_reason.empty()) return 3;
        if(installed && (d.vk_renderer.find("llvmpipe")==std::string::npos || d.cpu_frames)) return 4;
        for(std::size_t i=0;i<got.size();++i)
            if(!std::isfinite(got[i]) || std::abs(got[i]-reference[i])>4e-5f) return 5;
        if(environment()!=env || otherInstance()!=count) return 6;
    }
}
