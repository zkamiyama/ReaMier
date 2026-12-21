// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_contrast(float3 x,float4 a,float4 b,float alpha,float3 w) {
    x = (x-a.y)*a.x+a.y;
    return x;
}
