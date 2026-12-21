// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_monochrome(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    x = lerp(x,y*a.xyz,a.w);
    return x;
}
