// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_temporal_median(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return clamp(z,min(x,y),max(x,y));
}
