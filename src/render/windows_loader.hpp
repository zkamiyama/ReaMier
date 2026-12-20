// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include <vulkan/vulkan.h>
#include "backend_retry.hpp"
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <string>

namespace reamier::detail {
#define RM_VK(name) inline PFN_##name name{};
#include "vk_commands.inc"
#undef RM_VK

// All render workers, pipeline compilers and viewer swaps are nested inside
// a Compute lifetime. Only the first owner publishes, the last clears.
class LoaderLease {
    inline static std::mutex gate;
    inline static HMODULE module{};
    inline static unsigned owners{};
    static void clear() noexcept {
#define RM_VK(name) name=nullptr;
#include "vk_commands.inc"
#undef RM_VK
        if(module) FreeLibrary(module);
        module=nullptr;
    }
public:
    LoaderLease(const LoaderLease&)=delete;
    LoaderLease& operator=(const LoaderLease&)=delete;
    LoaderLease() {
        std::lock_guard<std::mutex> lock(gate);
        if(owners) { ++owners; return; }
        HMODULE owner{};
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&gate),&owner))
            throw std::runtime_error("Cannot locate Vulkan client");
        std::wstring path(32768,L'\0');
        auto n=GetModuleFileNameW(owner,path.data(),DWORD(path.size()));
        if(!n || n>=path.size()) throw std::runtime_error("Cannot locate Vulkan client directory");
        path.resize(n);
        const auto dll=std::filesystem::path(path).parent_path()/L"ReaMier/runtime/vulkan/reamier_vk_loader.dll";
        module=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        bool complete=true;
        if(module) {
#define RM_VK(name) name=reinterpret_cast<PFN_##name>(GetProcAddress(module,#name)); complete=complete && name!=nullptr;
#include "vk_commands.inc"
#undef RM_VK
        }
        if(!private_ready(module!=nullptr,complete)) {
            const bool missing=!module;
            clear();
            throw std::runtime_error(missing?"Private Vulkan loader unavailable":"Incomplete private Vulkan loader");
        }
        ++owners;
    }
    ~LoaderLease(){
        std::lock_guard<std::mutex> lock(gate);
        if(!--owners) clear();
    }
};
}
#endif
