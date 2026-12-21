// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_rolling_shutter(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    float t=float(xy.y)/max(1.f,p.canvas.y-1.f);
    return int(floor(t*a.z+.5f))==p.bounds.x ? y : z;
}
