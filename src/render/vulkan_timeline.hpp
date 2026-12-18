// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/working.hpp"
#include <vulkan/vulkan.h>
#include <cstring>
#ifdef REAMIER_GPU_TEST_HOOKS
#include <atomic>
#endif

namespace reamier::detail {
#ifdef REAMIER_GPU_TEST_HOOKS
// Simulate an older publisher for one compositor, without modifying MLT globals.
inline std::atomic<bool> omit_shared_features_once{false};
#endif

// Inspect the logical device's enabled feature chain. A physical-device query
// only tells us what could have been enabled. libplacebo can publish both forms.
inline bool timeline_feature(const void* features) {
    bool positive=false,negative=false;
    unsigned visited=0;
    for(auto* item=static_cast<const VkBaseInStructure*>(features);item;item=item->pNext) {
        if(++visited>256) return false; // refuse malformed or cyclic chains
        VkBool32 flag;
        if(item->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES)
            flag=reinterpret_cast<const VkPhysicalDeviceVulkan12Features*>(item)->timelineSemaphore;
        else if(item->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES)
            flag=reinterpret_cast<const VkPhysicalDeviceTimelineSemaphoreFeatures*>(item)->timelineSemaphore;
        else continue;
        if(flag==VK_TRUE) positive=true;
        else negative=true;
    }
    return published_timeline(positive,negative);
}

inline bool timeline_extension(const char* const* extensions,int count) {
    if(extensions) for(int i=0;i<count;++i)
        if(extensions[i] && !std::strcmp(extensions[i],VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME))
            return true;
    return false;
}

inline PFN_vkWaitSemaphores timeline_wait(VkDevice device,PFN_vkGetDeviceProcAddr lookup,
                                          bool core,bool khr,bool enabled) {
    if(!lookup || !timeline_enabled(core,khr,enabled)) return nullptr;
    auto fn=core?lookup(device,"vkWaitSemaphores"):nullptr;
    if(!fn && khr) fn=lookup(device,"vkWaitSemaphoresKHR");
    return reinterpret_cast<PFN_vkWaitSemaphores>(fn);
}

inline VkSemaphore create_timeline(VkDevice device,PFN_vkCreateSemaphore create) {
    VkSemaphoreTypeCreateInfo type{};
    type.sType=VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    type.semaphoreType=VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo info{};
    info.sType=VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    info.pNext=&type;
    VkSemaphore handle{};
    if(create && create(device,&info,nullptr,&handle)==VK_SUCCESS) return handle;
    return VK_NULL_HANDLE;
}
} // namespace reamier::detail
