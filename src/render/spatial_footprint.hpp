// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/point_registry.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>

namespace reamier::detail {
constexpr bool path_count(std::size_t n) {return n>=3 && n<=64;}
constexpr bool sibling_stage(bool sameFolder,std::size_t consumer,std::size_t source) {
    return sameFolder && consumer<source;
}
constexpr bool replay_layer(std::size_t target,std::size_t candidate,bool adjustment) {
    return target==candidate || (adjustment && target<candidate);
}
// Compile spatial kernels lazily, once per ID, never per slider value.
inline constexpr int catalog_first=int(PointId::box_blur);
inline constexpr int catalog_last=int(PointId::lens_reveal);
constexpr int stabilization_pass(bool similarity,int blocks) {
    return similarity && blocks>1 ? 3 : 2;
}
constexpr int guide_mode(bool preview,bool selected,int mode) {
    return preview && selected && mode>=1 && mode<=6 ? mode : 0;
}
constexpr bool ghost_count(std::size_t n) { return n<=64; }
constexpr int stop_stride(PointId id) {
    return id==PointId::beam || id==PointId::particles ? 8 : 6;
}
constexpr int reference_delta(bool future,int step,int iteration) {
    return future ? step : -iteration*step;
}
constexpr bool weighted_time(TimeMode mode) {
    return mode==TimeMode::decay || mode==TimeMode::average || mode==TimeMode::trail;
}
constexpr bool temporal_effect(PointId id) {
    return time_mode(id)!=TimeMode::none;
}
constexpr std::optional<std::size_t> time_prefix(std::size_t stages,std::size_t edge) {
    if(edge>=stages) return std::nullopt;
    return edge;
}
constexpr std::optional<std::size_t> upstream_cut(std::size_t consumer,std::size_t source) {
    if(!time_prefix(consumer,source)) return std::nullopt;
    return source+1;
}
constexpr std::int64_t earlier_frame(std::int64_t frame,std::int64_t distance) {
    return frame<distance ? 0 : frame-distance;
}
constexpr int catalog_slot(int id) {
    if(id>=catalog_first && id<=catalog_last) return id-1;
    if(id>=1024) {
        int slot=0;
        for(const auto& effect:point_effects) {
            if(int(effect.id)==id && effect.spatial && !temporal_effect(effect.id)) return slot;
            ++slot;
        }
    }
    return -1;
}
constexpr int catalog_key(int op,int id) {
    return op==spatial_dispatch && catalog_slot(id)>=0 ? (1<<22)+id : 0;
}
constexpr bool needs_warmup(bool first,std::uint64_t completed,std::uint64_t cold) {
    return first || completed<cold;
}
constexpr bool fits_stream(std::size_t used,std::size_t count,std::size_t limit) {
    return used<=limit && count<=limit-used;
}
constexpr std::size_t stream_start(std::uint64_t issued,std::uint64_t completed,std::size_t used) {
    return issued<=completed ? 0 : used;
}

enum class SpatialAxis { whole=0, horizontal=1, vertical=2 };
constexpr int blur_pass_count(PointId id) {
    return id==PointId::box_blur || id==PointId::gaussian_blur ? 2 : 1;
}
constexpr SpatialAxis blur_pass_axis(PointId id,int index) {
    if(blur_pass_count(id)==2) {
        if(index==0) return SpatialAxis::horizontal;
        if(index==1) return SpatialAxis::vertical;
    }
    return SpatialAxis::whole;
}
constexpr bool blur_valid_axis(PointId id,SpatialAxis axis) {
    return blur_pass_count(id)==2 ?
        axis==SpatialAxis::horizontal || axis==SpatialAxis::vertical : axis==SpatialAxis::whole;
}
constexpr bool blur_pass_needed(SpatialAxis axis,int radiusX) {
    // Omit only an identity horizontal pass; keep the final precision write.
    return axis!=SpatialAxis::horizontal || radiusX!=0;
}
constexpr int blur_pass_depth(SpatialAxis axis,int originalDepth) {
    return axis==SpatialAxis::horizontal ? 4 : originalDepth;
}
// Call with already-validated, rounded parameters. Input/output strips are
// full width; only vertical support contributes to the row halo.
constexpr int spatial_halo(PointId id,int first,int second) {
    if(int(id)>=1024) return package_halo(int(id));
    // Nonlocal transforms may sample any row. Never publish a trial strip.
    if ((int(id)>=63 && int(id)<=81) || id==PointId::raster_wave || id==PointId::mirror ||
        id==PointId::scatter || id==PointId::surface_lighting || id==PointId::shadow ||
        id==PointId::edge_light || id==PointId::light_rays || id==PointId::raindrops ||
        id==PointId::image_tiles || id==PointId::hair) return 4096;
    switch(id) {
    case PointId::radial_blur: case PointId::zoom_blur:
    case PointId::pinch: case PointId::mesh_warp: case PointId::vector_warp:
    case PointId::chromatic_aberration: case PointId::fisheye: case PointId::film_gate_weave:
    case PointId::directional_slide: case PointId::push: case PointId::lens_reveal: return 4096;
    case PointId::laplacian: return 1;
    case PointId::matte_open_close: return 2*first;
    case PointId::bilateral_blur: case PointId::bokeh_blur: case PointId::chroma_smoothing:
    case PointId::outline: case PointId::gradient_edge: case PointId::high_pass:
    case PointId::local_contrast: case PointId::oil_paint: case PointId::kuwahara:
    case PointId::edge_color_extend: case PointId::feather_matte:
    case PointId::dust_removal:
    case PointId::rough_edges:
    case PointId::color_smooth:
    case PointId::cartoon:
    case PointId::brush_strokes:
    case PointId::texturize:
    case PointId::bevel: return first;
    case PointId::box_blur: return second;
    case PointId::cross_blur:
    case PointId::emboss:
    case PointId::sharpen:
    case PointId::glow:
    case PointId::gaussian_blur:
    case PointId::unsharp_mask:
    case PointId::matte_morphology: return first;
    case PointId::directional_blur: return first ? first+1 : 0;
    case PointId::median_filter:
    case PointId::sobel_edges: return 1;
    case PointId::mosaic: return second/2;
    default: return 0;
    }
}
constexpr int blur_pass_halo(PointId id,int first,int second,SpatialAxis axis) {
    return axis==SpatialAxis::horizontal ? 0 : spatial_halo(id,first,second);
}
constexpr int accumulate_halo(int height,int current,int contribution) {
    return std::min(height,current+contribution);
}
}
