// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "yuv_preview_policy.hpp"
#include <memory>

namespace reamier::detail {
// Published only after the decoder has validated format, properties and every
// active row against a ref-counted backing buffer. The shared reference keeps
// those rows alive across a cursor advance/eviction and queued render callbacks.
struct Yuv420Sample {
    YuvPreviewMode mode=YuvPreviewMode::rgba;
    bool full=false, hd=false, nv12=false;
    std::shared_ptr<const void> owner;
    std::array<const std::uint8_t*,3> data{};
    std::array<int,3> stride{};
};
}
