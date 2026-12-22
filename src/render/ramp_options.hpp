// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace reamier::detail {
// Gradient Ramp options v1, process-local only. The parameter schema
// validates canvas in [0,1] and edges in [0,2] before this encoder.
constexpr int gradient_ramp_options(int canvas,int edges) {
    return canvas | (edges<<1);
}
}
