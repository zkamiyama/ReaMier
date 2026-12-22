// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

namespace reamier::update {
inline constexpr const char* repo="zkamiyama/ReaMier";
inline constexpr const char* releases="https://github.com/zkamiyama/ReaMier/releases";
inline constexpr const char* latest_api="https://api.github.com/repos/zkamiyama/ReaMier/releases/latest";
inline constexpr const char* asset_name="ReaMier-windows-x64-setup.exe";
inline constexpr std::uint64_t max_asset=1024ULL*1024*1024;
inline constexpr std::size_t max_metadata=1024*1024;

using Version=std::array<unsigned,3>;
using Digest=std::array<unsigned char,32>;
inline std::optional<Version> version(std::string_view s,bool tag) {
    if(tag) {
        if(s.empty() || s.front()!='v') return {};
        s.remove_prefix(1);
    }
    Version fields{};
    for(unsigned i=0;i<fields.size();++i) {
        const auto dot=s.find('.');
        const auto part=s.substr(0,dot);
        if(part.empty() || part.size()>6 || (part.size()>1&&part.front()=='0') ||
           (dot!=std::string_view::npos)!=(i+1<fields.size())) return {};
        for(char c:part) {
            if(c<'0'||c>'9') return {};
            fields[i]=fields[i]*10+unsigned(c-'0');
        }
        if(dot!=std::string_view::npos) s.remove_prefix(dot+1);
    }
    return fields;
}
inline std::string tag_of(const Version& v) {
    return "v"+std::to_string(v[0])+"."+std::to_string(v[1])+"."+std::to_string(v[2]);
}
inline std::optional<Digest> digest(std::string_view s) {
    if(s.size()!=71 || s.substr(0,7)!="sha256:") return {};
    Digest out{};
    const auto digit=[](char c)->int {
        if(c>='0'&&c<='9') return c-'0';
        if(c>='a'&&c<='f') return c-'a'+10;
        if(c>='A'&&c<='F') return c-'A'+10;
        return -1;
    };
    for(unsigned i=0;i<out.size();++i) {
        const int a=digit(s[7+2*i]),b=digit(s[8+2*i]);
        if(a<0||b<0) return {};
        out[i]=static_cast<unsigned char>(a*16+b);
    }
    return out;
}
struct Https { std::string_view host,target; };
inline std::optional<Https> https(std::string_view url) {
    if(url.size()>8192 || url.substr(0,8)!="https://") return {};
    for(unsigned char c:url) if(c<33 || c>126 || c=='\\' || c=='#') return {};
    url.remove_prefix(8);
    const auto slash=url.find('/');
    if(slash==std::string_view::npos || slash==0) return {};
    return Https{url.substr(0,slash),url.substr(slash)};
}
inline bool download_redirect(std::string_view url) {
    const auto parsed=https(url);
    return parsed && (parsed->host=="release-assets.githubusercontent.com" ||
                      parsed->host=="objects.githubusercontent.com");
}
inline std::string asset_url(const Version& v) {
    return std::string(releases)+"/download/"+tag_of(v)+"/"+asset_name;
}
struct Offer { Version version; Digest hash; std::uint64_t size; };
inline std::optional<Offer> parse_offer(std::string_view bytes,const Version& installed) {
    using Json=nlohmann::json;
    if(bytes.empty() || bytes.size()>max_metadata) throw std::runtime_error("Release metadata size is invalid.");
    const auto parsed=Json::parse(bytes.begin(),bytes.end(),[](int depth,Json::parse_event_t,Json&) {
        if(depth>24) throw std::runtime_error("Release metadata nesting is invalid.");
        return true;
    },false);
    if(!parsed.is_object() || parsed.value("draft",true) || parsed.value("prerelease",true))
        throw std::runtime_error("GitHub did not return a stable ReaMier release.");
    const auto newest=version(parsed.value("tag_name",std::string{}),true);
    if(!newest) throw std::runtime_error("The GitHub release version is invalid.");
    if(*newest<=installed) return {};
    const auto& assets=parsed.at("assets");
    if(!assets.is_array() || assets.size()>128) throw std::runtime_error("The release asset list is invalid.");
    std::optional<Offer> out;
    for(const auto& a:assets) {
        if(!a.is_object() || a.value("name",std::string{})!=asset_name) continue;
        if(out || a.value("state",std::string{})!="uploaded" ||
           a.value("browser_download_url",std::string{})!=asset_url(*newest) ||
           !a.contains("size") || !a["size"].is_number_unsigned())
            throw std::runtime_error("The official installer record is invalid.");
        const auto hash=digest(a.value("digest",std::string{}));
        const auto size=a["size"].get<std::uint64_t>();
        if(!hash || !size || size>max_asset)
            throw std::runtime_error("The installer has no valid GitHub SHA-256 or size.");
        out=Offer{*newest,*hash,size};
    }
    if(!out) throw std::runtime_error("This release has no verified Windows installer.");
    return out;
}
constexpr bool permit_launch(bool official,bool verified,bool confirmed) {
    return official && verified && confirmed;
}
}
