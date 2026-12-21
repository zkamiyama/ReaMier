// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_median_filter(int2 xy,float4 center) {
    float4 a=control4(0);
    return blend(center,spatialMedian(xy,a.y==0.f),a.x);
}
