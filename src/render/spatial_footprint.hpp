// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/point_registry.hpp"
#include <algorithm>

namespace reamier::detail {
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
    switch(id) {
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
