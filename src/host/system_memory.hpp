// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/memory_budget.hpp"
#include <charconv>
#include <fstream>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace reamier::host {
inline memory::Ram system_memory() {
    memory::Ram result;
#ifdef _WIN32
    MEMORYSTATUSEX info{};
    info.dwLength=sizeof(info);
    if(GlobalMemoryStatusEx(&info)) return {info.ullTotalPhys,info.ullAvailPhys};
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
        if(value.ec==std::errc{} && kb<=memory::unknown/1024) {
            if(key=="MemTotal") result.total=kb*1024;
            else result.available=kb*1024;
        }
        if(result.total && result.available!=memory::unknown) break;
    }
    // A cgroup v2 mount may expose its memory limit at the mount root or
    // under the process's kernel-provided relative group. Check both.
    auto read=[](const std::string& path){
        std::ifstream f(path);
        std::string token;
        std::uint64_t n=0;
        if(!(f>>token)) return memory::unknown;
        const auto v=std::from_chars(token.data(),token.data()+token.size(),n);
        return v.ec==std::errc{} && v.ptr==token.data()+token.size() ? n : memory::unknown;
    };
    auto limit=[&](const std::string& root){
        const auto max=read(root+"/memory.max");
        const auto used=read(root+"/memory.current");
        if(max==memory::unknown) return;
        result.total=result.total ? std::min(result.total,max) : max;
        result.available=used==memory::unknown ? std::min(result.available,max) :
            std::min(result.available,memory::remaining(max,used));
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
}
