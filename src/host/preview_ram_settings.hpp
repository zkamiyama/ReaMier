// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include <charconv>
#include <cstdio>
#include <string_view>

namespace reamier::host {
inline bool read_preview_performance(std::string_view text,RendererOptions& opts,preview_ram::HostRam host) {
    const auto comma=text.find(',');
    if(comma==text.npos)return false;
    auto first=text.substr(0,comma);
    const auto start=first.find_first_not_of(" \t");
    if(start==first.npos)return false;
    first=first.substr(start,first.find_last_not_of(" \t")-start+1);
    const bool automatic=first.size()==4 && (first[0]=='a' || first[0]=='A') &&
        (first[1]=='u' || first[1]=='U') && (first[2]=='t' || first[2]=='T') &&
        (first[3]=='o' || first[3]=='O');
    int ram=0;
    if(!automatic){
        if(first.size()>6)return false;
        if(!first.empty() && first.front()=='+'){
            first.remove_prefix(1);
            if(first.empty() || first.front()<'0' || first.front()>'9') return false;
        }
        const auto value=std::from_chars(first.data(),first.data()+first.size(),ram);
        if(value.ec!=std::errc{} || value.ptr!=first.data()+first.size() || ram<0)return false;
    }
    int disk=0,compression=0,scale=0,gpu=0;
    char extra=0;
    std::string rest(text.substr(comma+1));
    const bool autoDisk=rest.compare(0,5,"Auto,")==0 || rest.compare(0,5,"auto,")==0;
    if(autoDisk)rest.replace(0,4,"0");
    if(std::sscanf(rest.c_str(),"%6d,%1d,%1d,%6d%c",&disk,&compression,&scale,&gpu,&extra)!=4 || disk<0 ||
        (compression!=0 && compression!=1) || (scale!=1 && scale!=2 && scale!=3 && scale!=4 && scale!=8) ||
        gpu<16 || gpu>1024)return false;
    opts.auto_preview_ram=automatic;
    opts.auto_viewer_disk=autoDisk;
    opts.preview_bytes=automatic?preview_ram::estimate(host):std::uint64_t(ram)*preview_ram::MiB;
    opts.disk_bytes=std::uint64_t(disk)*preview_ram::MiB;
    opts.compress_preview=compression!=0;
    opts.preview_divisor=scale;
    opts.buffer_limit=std::uint64_t(gpu)*preview_ram::MiB;
    return true;
}
inline std::string preview_performance(const RendererOptions& o) {
    return (o.auto_preview_ram?std::string("Auto"):std::to_string(o.preview_bytes/preview_ram::MiB)) + "," +
        (o.auto_viewer_disk?std::string("Auto"):std::to_string(o.disk_bytes/preview_ram::MiB))+","+std::to_string(int(o.compress_preview))+","+
        std::to_string(o.preview_divisor)+","+std::to_string(o.buffer_limit/preview_ram::MiB);
}
}
