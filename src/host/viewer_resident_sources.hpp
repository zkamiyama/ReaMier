// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "runtime.hpp"
#include "reamier/original_media.hpp"
#include "reamier/native_coverage.hpp"
#include "reamier/point_registry.hpp"
#include "../render/spatial_footprint.hpp"
#include <filesystem>
#include <tuple>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <sys/stat.h>
#endif
namespace rv::resident {
struct Source {
    std::uint64_t volume{},index{},bytes{};
    std::int64_t changed{},subseconds{},verified{};
    bool operator==(const Source& other)const {
        return std::tie(volume,index,bytes,changed,subseconds,verified)==
            std::tie(other.volume,other.index,other.bytes,other.changed,other.subseconds,other.verified);
    }
};
// Conservative process-local identity for normalized stand-ins. It is not
// a content hash, filesystem snapshot or one-time cache import guarantee.
inline std::optional<Source> current_source(const reamier::MediaAsset& asset) {
    namespace fs=std::filesystem;
    if(asset.state!=reamier::MediaState::ready || !asset.exr_path.empty())return {};
    if(!asset.direct_original && (!asset.verified_mtime ||
       asset.id.rfind("prepared:",0)!=0 || asset.content_hash.size()!=64))return {};
    std::error_code ec;
    const auto path=fs::u8path(asset.path);
    if(!path.is_absolute() || !fs::is_regular_file(fs::symlink_status(path,ec)) || ec)return {};
    const auto time=fs::last_write_time(path,ec).time_since_epoch().count();
    if(ec)return {};
    if(asset.direct_original) {
        // Use the exact same inspection identity as the reader. This check
        // runs on both sides of replay, even when the decoder is bypassed.
        const auto stamp=reamier::original::file_identity(asset.path);
        if(!reamier::native_coverage::source_matches(!asset.original_file_identity.empty(),
                stamp && *stamp==asset.original_file_identity))return {};
    } else if(time!=*asset.verified_mtime)return {};
#ifdef _WIN32
    const auto root=path.root_name().native();
    if(root.size()!=2 || root.back()!=L':')return {}; // no UNC/device paths in this first opt-in
    auto handle=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                           nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return {};
    BY_HANDLE_FILE_INFORMATION name{};
    FILE_BASIC_INFO basic{};
    const bool ok=GetFileInformationByHandle(handle,&name) &&
        !(name.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) &&
        GetFileInformationByHandleEx(handle,FileBasicInfo,&basic,sizeof(basic));
    CloseHandle(handle);
    if(!ok)return {};
    return Source{name.dwVolumeSerialNumber,(std::uint64_t(name.nFileIndexHigh)<<32)|name.nFileIndexLow,
                  (std::uint64_t(name.nFileSizeHigh)<<32)|name.nFileSizeLow,basic.ChangeTime.QuadPart,0,time};
#elif defined(__linux__)
    struct stat info{};
    if(::lstat(path.c_str(),&info)!=0 || !S_ISREG(info.st_mode) || info.st_size<0)return {};
    return Source{std::uint64_t(info.st_dev),std::uint64_t(info.st_ino),std::uint64_t(info.st_size),
        std::int64_t(info.st_ctim.tv_sec),std::int64_t(info.st_ctim.tv_nsec),time};
#else
    return {};
#endif
}
inline bool predictable(const reamier::host::PreparedProject& snap,bool display=false) {
    using namespace reamier;
    if(snap.pending || !snap.proxies.empty() || (!display && snap.scene.media.size()>16) ||
       !snap.scene.ocio_config.empty() || snap.scene.placebo_finish)return false;
    // Per-frame display replay is safe for a closed graph. Cross-time
    // sharing is a separate, stricter decision taken by the RAW planner.
    const bool internal=display && !snap.preview_bake && !snap.preview_float &&
        !snap.scene.baked && !snap.scene.float_baked && !snap.scene.animation;
    auto known=[&](const auto& effects,const Clip* clip){
        for(const auto& fx:effects) if(fx.enabled) {
            const auto* spec=point_effect(fx.service);
            if(spec && detail::temporal_effect(spec->id)) {
                if(!internal || !clip || clip->id.empty() || clip->range.empty() ||
                   fx.id.empty() || fx.frames || fx.caption)return false;
                const auto it=fx.properties.find("upstream");
                if(it!=fx.properties.end() && it->second!="@input")return false;
            }
            if(!spec && fx.service!="reamier.brightness" && fx.service!="reamier.opacity" &&
               fx.service!="reamier.transform" && fx.service!="reamier.time_remap" &&
               fx.service!="reamier.parent")return false;
        }
        return true;
    };
    for(const auto& t:snap.scene.tracks){
        if(!known(t.effects,nullptr))return false;
        for(const auto& c:t.clips) {
            if(c.kind==LayerKind::composition) {
                if(!internal || c.source_id.empty() || c.composition_length<=Time{} ||
                   c.owner==c.source_id)return false;
                bool resolved=false;
                for(const auto& other:snap.scene.tracks)for(const auto& member:other.clips)
                    if(member.owner==c.source_id)resolved=true;
                if(!resolved)return false;
            }
            if(c.boundary==display_view || !known(c.effects,&c))return false;
        }
    }
    return true;
}
inline std::optional<std::vector<Source>> sources(const reamier::host::PreparedProject& snap) {
    std::vector<Source> stamps;
    stamps.reserve(snap.scene.media.size());
    for(const auto& asset:snap.scene.media) {
        auto checked=current_source(asset);
        if(!checked)return {};
        stamps.push_back(*checked);
    }
    return stamps;
}
}
