// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>

namespace reamier::d3dprobe {
using AdapterLuid = std::array<std::uint8_t,8>;
inline bool sameLuid(bool valid, const AdapterLuid& dxgi, const AdapterLuid& vulkan) noexcept {
    return valid && dxgi != AdapterLuid{} && dxgi == vulkan;
}
constexpr bool extent(unsigned w, unsigned h) noexcept {
    return w >= 32 && h >= 32 && w <= 4096 && h <= 4096 && w % 16 == 0 && h % 16 == 0;
}
struct Gates {
    bool hardware, validLuid, sameAdapter, singleNode, extensions, exactImage, computeQueue, sharedTexture;
};
constexpr bool ready(Gates x) noexcept {
    return x.hardware && x.validLuid && x.sameAdapter && x.singleNode &&
           x.extensions && x.exactImage && x.computeQueue && x.sharedTexture;
}
}
