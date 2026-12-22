// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include <charconv>
#include <string_view>

namespace reamier::host {
inline bool parse_performance(std::string_view value,RendererOptions& options,memory::Ram ram) {
    std::string_view fields[5];
    for(int n=0;n<5;++n){
        const auto cut=value.find(',');
        if((cut==value.npos)!=(n==4)) return false;
        auto token=value.substr(0,cut);
        const auto first=token.find_first_not_of(" \t");
        if(first==token.npos) return false;
        fields[n]=token.substr(first,token.find_last_not_of(" \t")-first+1);
        if(n<4) value.remove_prefix(cut+1);
    }
    auto number=[](std::string_view raw,int& n) {
        if(raw.empty()) return false;
        // The previous sscanf writer accepted optional plus signs.
        if(raw.front()=='+') {
            raw.remove_prefix(1);
            if(raw.empty() || raw.front()<'0' || raw.front()>'9') return false;
        }
        const auto r=std::from_chars(raw.data(),raw.data()+raw.size(),n);
        return r.ec==std::errc{} && r.ptr==raw.data()+raw.size();
    };
    auto automatic=[](std::string_view token) {
        return token.size()==4 && (token[0]=='a'||token[0]=='A') && (token[1]=='u'||token[1]=='U') &&
              (token[2]=='t'||token[2]=='T') && (token[3]=='o'||token[3]=='O');
    };
    const bool auto_ram=automatic(fields[0]),auto_gpu=automatic(fields[4]);
    int preview=0,disk=0,compression=0,scale=0,gpu=0;
    if((!auto_ram && (!number(fields[0],preview) || preview<0 || preview>999999)) ||
        !number(fields[1],disk) || disk<0 || disk>999999 ||
        !number(fields[2],compression) || (compression!=0 && compression!=1) ||
        !number(fields[3],scale) || (scale!=1 && scale!=2 && scale!=3 && scale!=4 && scale!=8) ||
        (!auto_gpu && (!number(fields[4],gpu) || gpu<16 || gpu>int(memory::gpu_ceiling/memory::MiB)))) return false;
    options.auto_preview_budget=auto_ram;
    options.auto_gpu_budget=auto_gpu;
    options.preview_bytes=auto_ram ? memory::preview(ram) : std::uint64_t(preview)*memory::MiB;
    options.buffer_limit=auto_gpu ? memory::GiB : std::uint64_t(gpu)*memory::MiB;
    options.disk_bytes=std::uint64_t(disk)*memory::MiB;
    options.compress_preview=compression!=0;
    options.preview_divisor=scale;
    return true;
}
inline std::string performance_fields(const RendererOptions& scene) {
    return (scene.auto_preview_budget ? "Auto" : std::to_string(scene.preview_bytes/memory::MiB))+","+
        std::to_string(scene.disk_bytes/memory::MiB)+","+
        (scene.compress_preview?"1":"0")+","+std::to_string(scene.preview_divisor)+","+
        (scene.auto_gpu_budget ? "Auto" : std::to_string(scene.buffer_limit/memory::MiB));
}
}
