// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vulkan/vulkan.h>
#include <filesystem>
#include <string>
#include <stdexcept>

namespace reamier::detail {
// The owner must destroy its VkInstance before releasing this module.
class PrivateDriver {
    HMODULE library{};
    VkDirectDriverLoadingInfoLUNARG driver{VK_STRUCTURE_TYPE_DIRECT_DRIVER_LOADING_INFO_LUNARG};
    VkDirectDriverLoadingListLUNARG list{VK_STRUCTURE_TYPE_DIRECT_DRIVER_LOADING_LIST_LUNARG};
    const char* extensions[3]{};
public:
    PrivateDriver()=default;
    PrivateDriver(const PrivateDriver&)=delete;
    ~PrivateDriver(){ if(library) FreeLibrary(library); }

    void attach(VkInstanceCreateInfo& ic) {
        static const int anchor=0;
        HMODULE owner{};
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&anchor),&owner))
            throw std::runtime_error("Cannot locate ReaMier module");
        std::wstring path(32768,L'\0');
        auto n=GetModuleFileNameW(owner,path.data(),DWORD(path.size()));
        if(!n || n>=path.size()) throw std::runtime_error("Cannot resolve ReaMier directory");
        path.resize(n);
        const auto file=std::filesystem::path(path).parent_path()/L"ReaMier/runtime/lavapipe/reamier_lvp.dll";
        library=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!library) throw std::runtime_error("Private Lavapipe load failed: "+std::to_string(GetLastError()));
        driver.pfnGetInstanceProcAddr=reinterpret_cast<PFN_vkGetInstanceProcAddrLUNARG>(
            GetProcAddress(library,"vk_icdGetInstanceProcAddr"));
        if(!driver.pfnGetInstanceProcAddr) throw std::runtime_error("Missing Lavapipe ICD entry");
        list.mode=VK_DIRECT_DRIVER_LOADING_MODE_EXCLUSIVE_LUNARG;
        list.driverCount=1;
        list.pDrivers=&driver;
        list.pNext=ic.pNext;
        ic.pNext=&list;
        if(ic.enabledExtensionCount>2) throw std::runtime_error("Unexpected instance extensions");
        for(unsigned i=0;i<ic.enabledExtensionCount;++i) extensions[i]=ic.ppEnabledExtensionNames[i];
        extensions[ic.enabledExtensionCount++]=VK_LUNARG_DIRECT_DRIVER_LOADING_EXTENSION_NAME;
        ic.ppEnabledExtensionNames=extensions;
    }
};
}
#endif
