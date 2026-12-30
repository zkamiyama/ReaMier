// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include "reamier/working.hpp"
#include <cstdint>
#include <filesystem>

namespace rv::disk {
constexpr std::uint64_t auto_mib(std::uint64_t saved,std::uint64_t totalKiB) noexcept {
    return saved?saved:(totalKiB>=2048?totalKiB/2048:1024);
}
constexpr std::uint64_t budget(bool automatic,std::uint64_t viewer,std::uint64_t installed,
                               std::uint64_t manual) noexcept {
    return automatic?installed:(manual?manual:viewer/2);
}
inline std::uint64_t limit(const reamier::RendererOptions& opts) noexcept {
    return budget(opts.auto_viewer_disk,reamier::disk_shares(opts.disk_bytes,true).viewer,
                  opts.viewer_auto_bytes,opts.viewer_disk_bytes);
}
inline std::filesystem::path directory(const reamier::RendererOptions& opts) {
    // Only ever manage our subfolder. No filesystem IO on the UI thread.
    namespace fs=std::filesystem;
    const auto parent=opts.viewer_cache_parent.empty()?fs::u8path(opts.checkpoint_directory).parent_path():
                                                    fs::u8path(opts.viewer_cache_parent);
    return parent.is_absolute()?parent/"ViewerCache":fs::path{};
}
constexpr bool same(bool currentAuto,bool nextAuto,std::uint64_t currentBytes,std::uint64_t nextBytes) noexcept {
    return currentAuto==nextAuto && currentBytes==nextBytes;
}
inline bool same(const reamier::RendererOptions& a,const reamier::RendererOptions& b) noexcept {
    return same(a.auto_viewer_disk,b.auto_viewer_disk,a.disk_bytes,b.disk_bytes) &&
        a.viewer_auto_bytes==b.viewer_auto_bytes && a.viewer_disk_bytes==b.viewer_disk_bytes &&
        a.viewer_cache_parent==b.viewer_cache_parent;
}
constexpr std::int64_t advance(std::int64_t cursor,std::int64_t after,bool current) noexcept {
    return current && after>cursor ? after:cursor;
}
constexpr bool fits(std::uint64_t used,std::uint64_t bytes,std::uint64_t budget) noexcept {
    return bytes && used<=budget && bytes<=budget-used;
}
constexpr bool permit(bool idle,bool current,bool healthy,bool known) noexcept {
    return idle && current && healthy && known;
}
constexpr bool admit(bool current,bool sameKey,bool valid,bool complete) noexcept {
    return current && sameKey && valid && complete;
}
}
