// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_stabilization(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    float4 field=readMask(0);
    float2 q=float2(xy);
    float2 r=q-(4.f*float2((int2(p.canvas)+7)/8)-.5f);
    float2 d=field.xy+field.z*r+field.w*float2(-r.y,r.x);
    return timeSample(q-a.w*d,false);
}
