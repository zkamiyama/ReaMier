// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_black_and_white(float3 x,float4 a,float4 b,float alpha,float3 w) {
    x = dot(x,a.xyz);
    return x;
}
