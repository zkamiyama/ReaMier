// SPDX-License-Identifier: GPL-3.0-or-later
#include "d3d11va_preflight_policy.hpp"
#include <iostream>

int main() {
    using namespace reamier::d3dprobe;
    unsigned flags, expected, count = 0;
    while (std::cin >> flags >> expected) {
        const auto bit = [=](unsigned i) { return (flags & (1u << i)) != 0; };
        Gates g{bit(0),bit(1),bit(2),bit(3),bit(4),bit(5),bit(6),bit(7)};
        if (ready(g) != bool(expected) || flags != count++) return 1;
    }
    AdapterLuid a{1,0,2,0,3,0,4,0}, b{1,0,2,0,3,0,4,1}, zero{};
    if (!sameLuid(true,a,a) || sameLuid(false,a,a) || sameLuid(true,a,b) ||
        sameLuid(true,zero,zero) || !extent(96,64) || extent(0,64) ||
        extent(95,64) || extent(96,65) || extent(4112,64)) return 2;
    if (count != 256) return 3;
    std::cout << count << " D3D11VA preflight decisions match Lean\n";
}
