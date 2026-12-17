// SPDX-License-Identifier: Unlicense
#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <stdexcept>

namespace reamier {
struct Working {
    int depth = 0, space = 0;
};
inline constexpr const char* depths[]{"inherit","8","16","16f","32f"};
inline constexpr const char* spaces[]{"inherit","srgb","linear","rec709","acescg"};

inline bool parse_working(const std::string& text, Working& result, bool root=false) {
    for (int d=root; d<=4; ++d)
        for (int s=root; s<=4; ++s)
            if (text==std::string(depths[d])+","+spaces[s]) {
                result={d,s};
                return true;
            }
    return false;
}
inline Working resolve_working(Working root, Working local) {
    return {local.depth ? local.depth : root.depth,local.space ? local.space : root.space};
}
inline float sample_depth(float x,int depth) {
    if (depth==4) return x;
    if (depth==3) {
        const float a=std::min(std::abs(x),65504.f);
        const int exponent=a<0x1p-14f ? -24 : std::ilogb(a)-10;
        return std::copysign(std::ldexp(std::nearbyint(std::ldexp(a,-exponent)),exponent),x);
    }
    const float max=depth==1 ? 255.f : 65535.f;
    return std::round(std::clamp(x,0.f,1.f)*max)/max;
}
inline float linear_srgb(float x) {
    return x<=.04045f ? x/12.92f : std::pow((x+.055f)/1.055f,2.4f);
}
inline float encoded_srgb(float x) {
    return x<=.0031308f ? x*12.92f : 1.055f*std::pow(x,1.f/2.4f)-.055f;
}
}
