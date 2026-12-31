// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/preview_ram_quota.hpp"
#include <charconv>
#include <chrono>
#include <fstream>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif

namespace reamier::host {
inline preview_ram::HostRam system_memory() {
    preview_ram::HostRam result;
#ifdef _WIN32
    // GlobalMemoryStatusEx reports OS-usable memory. Query the installed
    // size once at startup so firmware-reserved pages do not move Auto.
    static const std::uint64_t installed=[]() -> std::uint64_t {
        ULONGLONG kib=0;
        return GetPhysicallyInstalledSystemMemory(&kib) && kib<=preview_ram::unknown/1024?kib*1024:0;
    }();
    MEMORYSTATUSEX info{};
    info.dwLength=sizeof(info);
    if(GlobalMemoryStatusEx(&info)) return {installed?installed:info.ullTotalPhys,info.ullAvailPhys};
#elif defined(__APPLE__)
    std::size_t size=sizeof(result.total);
    if(sysctlbyname("hw.memsize",&result.total,&size,nullptr,0)!=0)result.total=0;
    const auto host=mach_host_self();
    vm_size_t page=0;
    vm_statistics64_data_t stats{};
    mach_msg_type_number_t count=HOST_VM_INFO64_COUNT;
    if(host_page_size(host,&page)==KERN_SUCCESS && page &&
       host_statistics64(host,HOST_VM_INFO64,reinterpret_cast<host_info64_t>(&stats),&count)==KERN_SUCCESS) {
        const auto pages=std::uint64_t(stats.free_count)+stats.inactive_count;
        if(pages<=preview_ram::unknown/page)result.available=pages*page;
    }
    mach_port_deallocate(mach_task_self(),host);
#elif defined(__linux__)
    std::ifstream mem("/proc/meminfo");
    std::string line;
    while(std::getline(mem,line)){
        const auto colon=line.find(':');
        if(colon==std::string::npos) continue;
        auto key=line.substr(0,colon);
        if(key!="MemTotal" && key!="MemAvailable") continue;
        const auto first=line.find_first_not_of(" \t",colon+1);
        if(first==std::string::npos) continue;
        std::uint64_t kb=0;
        const auto value=std::from_chars(line.data()+first,line.data()+line.size(),kb);
        if(value.ec==std::errc{} && kb<=preview_ram::unknown/1024) {
            if(key=="MemTotal") result.total=kb*1024;
            else result.available=kb*1024;
        }
        if(result.total && result.available!=preview_ram::unknown) break;
    }
    // A cgroup v2 mount may expose its memory limit at the mount root or
    // under the process's kernel-provided relative group. Check both.
    auto read=[](const std::string& path){
        std::ifstream f(path);
        std::string token;
        std::uint64_t n=0;
        if(!(f>>token)) return preview_ram::unknown;
        const auto v=std::from_chars(token.data(),token.data()+token.size(),n);
        return v.ec==std::errc{} && v.ptr==token.data()+token.size() ? n : preview_ram::unknown;
    };
    auto limit=[&](const std::string& root){
        const auto max=read(root+"/memory.max");
        const auto used=read(root+"/memory.current");
        if(max==preview_ram::unknown) return;
        result.total=result.total ? std::min(result.total,max) : max;
        result.available=used==preview_ram::unknown ? std::min(result.available,max) :
            std::min(result.available,(max>used?max-used:0));
    };
    const std::string root="/sys/fs/cgroup";
    limit(root);
    std::ifstream groups("/proc/self/cgroup");
    while(std::getline(groups,line)){
        if(line.rfind("0::/",0)!=0 || line.size()<=4 || line.find("..")!=std::string::npos) continue;
        auto path=line.substr(3);
        // Include any tighter parent, not only the immediate group.
        for(std::size_t n=path.find('/',1);n!=std::string::npos;n=path.find('/',n+1))
            limit(root+path.substr(0,n));
        limit(root+path);
        break;
    }
#endif
    return result;
}
inline void sample_preview_ram(const std::shared_ptr<preview_ram::Quota>& quota) {
    if(!quota)return;
    const auto now=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    if(now>0 && quota->claim_sample(std::uint64_t(now))) quota->observe(system_memory());
}

}
