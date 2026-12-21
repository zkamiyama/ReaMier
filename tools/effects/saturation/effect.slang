// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_saturation(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    x = y + a.x*(x-y);
    return x;
}
