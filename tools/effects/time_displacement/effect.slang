// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_time_displacement(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return int(floor(saturate(timeY(x))*a.z+.5f))==p.bounds.x ? y : z;
}
