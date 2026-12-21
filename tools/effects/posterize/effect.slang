// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_posterize(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float bins = a.x-1.f;
    x = floor(clamp(x,0.f,1.f)*bins+.5f)/bins;
    return x;
}
