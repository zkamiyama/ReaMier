// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/point_registry.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>

namespace reamier::detail {
constexpr int absolute_frame(PointId id,int first,int third) {
    return id==PointId::frame_hold ? first : third;
}
constexpr bool path_count(std::size_t n) {return n>=3 && n<=64;}
constexpr bool sibling_stage(bool sameFolder,std::size_t consumer,std::size_t source) {
    return sameFolder && consumer<source;
}
constexpr bool replay_layer(std::size_t target,std::size_t candidate,bool adjustment) {
    return target==candidate || (adjustment && target<candidate);
}
// Prepare spatial kernels once per ID, never per slider value.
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
    return payload(id)==Payload::profile ? 8 : 6;
}
constexpr std::optional<std::size_t> package_input_slot(bool spatial,int slot,std::size_t count) {
    if(!spatial || slot<0 || std::size_t(slot)>=count) return std::nullopt;
    return std::size_t(slot);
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
    if((id>=catalog_first && id<=catalog_last) || id==int(PointId::cloner)) return id-1;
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
    return package_passes(int(id))>0 ? 2 : 1;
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
    return std::max(0,package_halo(int(id),first,second));
}
constexpr int blur_pass_halo(PointId id,int first,int second,SpatialAxis axis) {
    return axis==SpatialAxis::horizontal ? 0 : spatial_halo(id,first,second);
}
constexpr int accumulate_halo(int height,int current,int contribution) {
    return std::min(height,current+contribution);
}
}
