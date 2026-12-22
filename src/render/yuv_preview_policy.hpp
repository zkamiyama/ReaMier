// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace reamier::detail {
enum class YuvPreviewMode : unsigned { rgba=0, centered=1 };
inline YuvPreviewMode yuv_preview_mode(bool wanted,bool standard,bool centered,int major,int layout,int w,int h) {
    if(!wanted || !standard || !centered || w<32 || h<32 || w%16 || h%16) return YuvPreviewMode::rgba;
    if(major>=7 && major<=10 && (layout==1 || layout==2)) return YuvPreviewMode::centered;
    return YuvPreviewMode::rgba;
}
struct Yuv420Packing {
    std::array<std::size_t,3> offsets{},row_bytes{};
    std::array<int,3> rows{};
    std::size_t total=0;
};
// Caller has already checked bounded dimensions and 16-pixel alignment.
// As a result every plane starts and ends at a four-byte word boundary.
inline Yuv420Packing packed_yuv420(int w,int h,bool nv12) {
    const std::size_t y=std::size_t(w)*h;
    return {{0,y,y+y/4},{std::size_t(w),std::size_t(nv12?w:w/2),std::size_t(nv12?0:w/2)},
            {h,h/2,nv12?0:h/2},y+y/2};
}
inline bool plane_inside(std::size_t origin,int stride,std::size_t active,int rows,std::size_t size) {
    if(origin>size || active==0 || rows<=0 || stride==0) return false;
    const std::uint64_t pitch=stride<0 ? -std::int64_t(stride) : stride;
    if(pitch<active || active>size-origin) return false;
    return pitch*std::uint64_t(rows-1) <= (stride<0?origin:size-origin-active);
}
inline void copy_yuv_rows(std::uint8_t* to,const std::uint8_t* from,int stride,std::size_t active,int rows) {
    if(stride>0 && std::size_t(stride)==active) {
        std::memcpy(to,from,active*rows);
        return;
    }
    for(int i=0;i<rows;++i)
        std::memcpy(to+std::size_t(i)*active,from+std::ptrdiff_t(i)*stride,active);
}
}
