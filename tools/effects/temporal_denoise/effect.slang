// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_temporal_denoise(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    float2 d=(float2(timeY(y),timeY(z))-timeY(x))/a.z;
    float2 w=exp(-.5f*d*d);
    return (x+y*w.x+z*w.y)/(1.f+w.x+w.y);
}
