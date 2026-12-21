// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_coverage_shift(int2 xy, float4 center) {
    float4 value = spatialLoad(xy+int2(0,1),true);
    for (int i=0;i<8;i++) value *= 2.f*control(i);
    return value*control(8);
}
