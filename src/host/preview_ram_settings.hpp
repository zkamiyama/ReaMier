// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_disk_policy.hpp"
#include <array>
#include <charconv>
#include <fstream>
#include <string_view>

namespace reamier::host {
namespace preview_fields {
inline std::string_view trim(std::string_view s) {
    const auto i=s.find_first_not_of(" \t");
    return i==s.npos?std::string_view{}:s.substr(i,s.find_last_not_of(" \t")-i+1);
}
inline bool automatic(std::string_view s) {
    return s.size()==4 && (s[0]=='a' || s[0]=='A') && (s[1]=='u' || s[1]=='U') &&
        (s[2]=='t' || s[2]=='T') && (s[3]=='o' || s[3]=='O');
}
inline bool number(std::string_view s,std::uint64_t& value) {
    if(s.empty())return false;
    const auto result=std::from_chars(s.data(),s.data()+s.size(),value);
    return result.ec==std::errc{} && result.ptr==s.data()+s.size();
}
inline bool suffix(std::string_view& s,std::string_view ending) {
    if(s.size()<ending.size() || s.substr(s.size()-ending.size())!=ending)return false;
    s=trim(s.substr(0,s.size()-ending.size()));
    return true;
}
template<std::size_t N>
inline bool split(std::string_view text,char delimiter,std::array<std::string_view,N>& fields) {
    for(std::size_t i=0;i<N;++i) {
        const auto pos=text.find(delimiter);
        fields[i]=trim(text.substr(0,pos));
        if(pos==text.npos)return i+1==N;
        text.remove_prefix(pos+1);
    }
    return false;
}
}

// This tiny, installer-owned snapshot is consulted once at startup. A ZIP
// installation or invalid snapshot uses the independent 1 GiB disk default.
inline std::uint64_t viewer_auto_bytes(const std::filesystem::path& root,std::uint64_t totalBytes) {
    std::uint64_t saved=0;
    std::ifstream file(root/"viewer-cache-mib.txt",std::ios::binary);
    char data[32];
    if(file && !file.read(data,sizeof data) && file.eof()) {
        std::string_view s(data,std::size_t(file.gcount()));
        if(!s.empty() && s.back()=='\n')s.remove_suffix(1);
        if(!s.empty() && s.back()=='\r')s.remove_suffix(1);
        if(!preview_fields::number(s,saved) || saved>UINT64_MAX/preview_ram::MiB)saved=0;
    }
    return rv::disk::auto_mib(saved,totalBytes/1024)*preview_ram::MiB;
}
inline bool valid_cache_parent(std::string_view text) {
    if(text.empty())return true;
    if(text.size()>2048 || text.find_first_of("|\r\n")!=text.npos || text.find('\0')!=text.npos)return false;
    try {
        const auto path=std::filesystem::u8path(text);
        if(!path.is_absolute())return false;
#ifdef _WIN32
        if(path.root_name().native().size()!=2 || text.find_first_of("<>:\"?*",2)!=text.npos)return false;
#endif
        for(const auto& part:path)if(part=="..")return false;
        return true;
    } catch(...) {return false;}
}

// The stored five-field CSV keeps bare numbers in shared MiB. A tagged
// GiB value belongs only to the Viewer and must not enlarge other caches.
inline bool read_preview_performance(std::string_view text,RendererOptions& opts,preview_ram::HostRam host) {
    using namespace preview_fields;
    using namespace preview_ram;
    std::array<std::string_view,5> f;
    if(!split(text,',',f))return false;
    const bool autoRam=automatic(f[0]),autoDisk=automatic(f[1]);
    const bool dedicated=suffix(f[1],"GiB");
    std::uint64_t ram=0,disk=0,compression=0,scale=0,gpu=0;
    if(!f[0].empty() && f[0].front()=='+')f[0].remove_prefix(1);
    if(!f[1].empty() && f[1].front()=='+')f[1].remove_prefix(1);
    if((!autoRam && (!number(f[0],ram) || ram>999999)) ||
       (!autoDisk && (!number(f[1],disk) || disk>(dedicated?UINT64_MAX/GiB:999999))) ||
       !number(f[2],compression) || compression>1 || !number(f[3],scale) ||
       (scale!=1 && scale!=2 && scale!=3 && scale!=4 && scale!=8) ||
       !number(f[4],gpu) || gpu<16 || gpu>1024)return false;
    opts.auto_preview_ram=autoRam;
    opts.auto_viewer_disk=autoDisk;
    opts.preview_bytes=autoRam?estimate(host):ram*MiB;
    opts.disk_bytes=dedicated?0:disk*MiB;
    opts.viewer_disk_bytes=dedicated?disk*GiB:0;
    opts.compress_preview=compression!=0;
    opts.preview_divisor=int(scale);
    opts.buffer_limit=gpu*MiB;
    return true;
}
inline std::string preview_performance(const RendererOptions& o,bool dialog=false) {
    const auto separator=dialog?"|":",";
    std::string disk="Auto";
    if(!o.auto_viewer_disk) {
        if(o.viewer_disk_bytes)disk=std::to_string(o.viewer_disk_bytes/preview_ram::GiB)+(dialog?"":"GiB");
        else disk=std::to_string(o.disk_bytes/preview_ram::MiB)+(dialog && o.disk_bytes?" MiB shared":"");
    }
    return (o.auto_preview_ram?std::string("Auto"):std::to_string(o.preview_bytes/preview_ram::MiB))+
        separator+disk+separator+std::to_string(int(o.compress_preview))+separator+
        std::to_string(o.preview_divisor)+separator+std::to_string(o.buffer_limit/preview_ram::MiB);
}
inline std::string preview_dialog(const RendererOptions& o) {
    return preview_performance(o,true)+"|"+(o.viewer_cache_parent.empty()?"Default":o.viewer_cache_parent);
}
inline bool read_preview_dialog(std::string_view text,RendererOptions& options) {
    using namespace preview_fields;
    std::array<std::string_view,6> f;
    if(!split(text,'|',f))return false;
    if(f[5]=="Default" || f[5]=="default")f[5]={};
    if(!valid_cache_parent(f[5]))return false;
    std::string wire;
    const bool shared=suffix(f[1],"MiB shared");
    if(!shared)suffix(f[1],"GiB");
    for(unsigned i=0;i<5;++i) {
        if(f[i].empty() || f[i].find(',')!=text.npos)return false;
        if(i)wire+=',';
        wire+=f[i];
        if(i==1 && !shared && !automatic(f[i]))wire+="GiB";
    }
    auto next=options;
    const auto memory=options.preview_quota?options.preview_quota->last_observation():preview_ram::HostRam{};
    if(!read_preview_performance(wire,next,memory))return false;
    next.viewer_cache_parent=std::string(f[5]);
    options=std::move(next);
    return true;
}
}
