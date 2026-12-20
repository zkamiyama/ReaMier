// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/point_registry.hpp"
#include <algorithm>

namespace reamier::detail {
// Call with already-validated, rounded parameters. Input/output strips are
// full width; only vertical support contributes to the row halo.
constexpr int spatial_halo(PointId id,int first,int second) {
    switch(id) {
    case PointId::box_blur: return second;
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
constexpr int accumulate_halo(int height,int current,int contribution) {
    return std::min(height,current+contribution);
}
}
