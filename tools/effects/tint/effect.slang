// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_tint(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    float3 lo = a.xyz, hi = float3(a.w,b.x,b.y);
    x = x + b.z*(lo+(hi-lo)*y-x);
    return x;
}
