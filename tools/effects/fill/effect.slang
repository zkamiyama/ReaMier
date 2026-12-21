// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_fill(float3 x,float4 a,float4 b,float alpha,float3 w) {
    x = lerp(x,a.xyz,a.w);
    return x;
}
