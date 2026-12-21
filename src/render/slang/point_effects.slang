// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_ids.slang"

// Kernels use straight, scene-linear RGB in the working primaries. Transfer
// functions are applied only at entry and exit; no gamut mapping takes place.
float3 lumaWeights(int space) {
    return space == 4 ? float3(.27222872f,.67408177f,.05368952f)
                      : float3(.2126f,.7152f,.0722f);
}
float3 signedPower(float3 x, float exponent) {
    return select(x < 0.f,-1.f,1.f) * pow(abs(x),float3(exponent));
}
float swizzleChannel(float3 rgb, float alpha, float luma, int channel) {
    if (channel < 3) return rgb[channel];
    if (channel == 3) return alpha;
    if (channel == 4) return luma;
    return channel == 6 ? 1.f : 0.f;
}
#include "packages.slang"
float4 standalonePoint(float4 v, int id, int space, float4 a, float4 b) {
    // Don't divide a transparent pixel by zero or erase additive RGB.
    // All effects in this catalog leave coverage unchanged.
    if (v.a <= 0.f) return v;
    float3 x = v.rgb/v.a;
    x = float3(decodeChannel(x.r,space),decodeChannel(x.g,space),decodeChannel(x.b,space));
    float3 w = lumaWeights(space);
    x=packagePoint(id,x,a,b,v.a,w);
    x = float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space));
    return float4(x*v.a,v.a);
}
