// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_channel_gamma(float3 x,float4 a,float4 b,float alpha,float3 w) {
    x = sign(x)*pow(abs(x),1.f/a.xyz);
    return x;
}
