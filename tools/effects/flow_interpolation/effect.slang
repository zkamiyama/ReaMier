// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_flow_interpolation(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    float2 d=timeVector(xy);
    float2 q=float2(xy);
    return lerp(timeSample(q-a.w*d,false),timeSample(q+(1.f-a.w)*d,true),a.w);
}
