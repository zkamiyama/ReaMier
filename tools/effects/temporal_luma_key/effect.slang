// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_temporal_luma_key(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return abs(timeY(x)-timeY(y))<=a.z?float4(0.f):x;
}
