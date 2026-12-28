// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_effects.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#define NOMINMAX
#include <windows.h>
#include "viewer_ram_transfer.hpp"

static std::vector<std::string> environment() {
    std::vector<std::string> result;
    for(auto k:{"VK_DRIVER_FILES","VK_ICD_FILENAMES","VK_ADD_DRIVER_FILES","VK_LAYER_PATH","LP_NUM_THREADS","PATH"}) {
        auto v=std::getenv(k);
        result.emplace_back(v?v:"<unset>");
    }
    return result;
}
static unsigned otherInstance() {
    // Never load the host's Vulkan runtime. Observe a preloaded peer if present.
    const auto peer=GetModuleHandleW(L"vulkan-1.dll");
    if(!peer) return 0;
    const auto vkCreateInstance=reinterpret_cast<PFN_vkCreateInstance>(GetProcAddress(peer,"vkCreateInstance"));
    const auto vkEnumeratePhysicalDevices=reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(GetProcAddress(peer,"vkEnumeratePhysicalDevices"));
    const auto vkDestroyInstance=reinterpret_cast<PFN_vkDestroyInstance>(GetProcAddress(peer,"vkDestroyInstance"));
    if(!vkCreateInstance || !vkEnumeratePhysicalDevices || !vkDestroyInstance) return 0;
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
    Renderer cpu; // Initialize MLT before taking the private driver baseline.
    const auto env=environment();
    auto peer=GetModuleHandleW(L"vulkan-1.dll");
    const auto count=otherInstance();
    Renderer automatic(RendererOptions{RenderBackend::automatic});
    auto scene=point_fixture::source();
    scene.tracks.front().effects={point_fixture::effect("reamier.invert")};
    for(auto rgb:{0x804020,0x223344}) {
        scene.tracks.front().clips.front().rgb=rgb;
        auto reference=point_fixture::capture(cpu,scene);
        auto got=point_fixture::capture(automatic,scene);
        auto d=automatic.diagnostics();
        std::cout<<d.active_backend<<" "<<d.vk_renderer<<" attempts="<<d.gpu_attempts<<" "<<d.fallback_reason<<std::endl;
        if(std::string(argv[1])=="missing" && d.fallback_reason.find("Private Vulkan loader unavailable")==std::string::npos) return 8;
        if(std::string(argv[1])=="incomplete" && d.fallback_reason.find("Incomplete private Vulkan loader")==std::string::npos) return 9;
        if(std::string(argv[1])=="absent" && d.fallback_reason.find("Private Lavapipe load failed")==std::string::npos) return 10;
        if(d.gpu_attempts!=2 || d.hardware_accelerated || d.software_vulkan!=installed ||
           d.active_backend!=(installed?"vulkan-software":"cpu") || d.fallback_reason.empty()) { std::cerr<<"failed check 3"<<std::endl; return 3; }
        if(installed && (d.vk_renderer.find("llvmpipe")==std::string::npos || d.cpu_frames)) { std::cerr<<"failed check 4"<<std::endl; return 4; }
        for(std::size_t i=0;i<got.size();++i)
            if(!std::isfinite(got[i]) || std::abs(got[i]-reference[i])>4e-5f) { std::cerr<<"failed check 5"<<std::endl; return 5; }
        if(environment()!=env) { std::cerr<<"driver environment changed\n"; return 6; }
        if(GetModuleHandleW(L"vulkan-1.dll")!=peer || otherInstance()!=count) { std::cerr<<"unrelated instance changed\n"; return 7; }
    }
    if(installed) {
        try {viewer_ram_test::verify();}
        catch(const std::exception& e) {std::cerr<<e.what()<<std::endl;return 11;}
    }
}
