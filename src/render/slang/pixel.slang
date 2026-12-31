// SPDX-License-Identifier: GPL-3.0-or-later
// Inputs and outputs are premultiplied. Scalar parameters are per dispatch.
interface IPixelEffect {
    float4 evaluate(float4 v);
}
struct Brightness : IPixelEffect {
    float gain;
    bool managed;
    [ForceInline]
    float4 evaluate(float4 v) {
        float3 rgb = v.rgb * gain;
        return float4(managed ? rgb : select(rgb < v.aaa, rgb, v.aaa), v.a);
    }
}
struct Opacity : IPixelEffect {
    float factor;
    [ForceInline]
    float4 evaluate(float4 v) { return v * factor; }
}
[ForceInline]
float4 apply<T : IPixelEffect>(T fx, float4 v) { return fx.evaluate(v); }
[ForceInline]
float4 pointEffect(int op, float4 v, float amount, bool managed) {
    if (op == 1) {
        Opacity fx = {amount};
        return apply(fx, v);
    }
    Brightness fx = {amount, managed};
    return apply(fx, v);
}
float4 blend(float4 a, float4 b, float t) { return a * (1.f-t) + b * t; }
[ForceInline]
float4 over(float4 a, float4 b) { return a + b * (1.f-a.a); }

#define RM_MERGE_SLANG
#include "../../../include/reamier/merge.hpp"
#undef RM_MERGE_SLANG
float4 mergeLayers(float4 a,float4 b,int mode) {
    if(mode==0)return over(a,b);
    return float4(merge_channel(mode,a.r,a.a,b.r,b.a,false),
                  merge_channel(mode,a.g,a.a,b.g,b.a,false),
                  merge_channel(mode,a.b,a.a,b.b,b.a,false),
                  merge_channel(mode,a.a,a.a,b.a,b.a,true));
}

#ifndef RM_CPU
float2 unpackHalf2x16(uint word) {
    return spirv_asm { result:$$float2 = OpExtInst glsl450 UnpackHalf2x16 $word };
}
#endif
[ForceInline]
uint4 quantize(float4 v, float m) {
    float4 bounded = select(v > 0.f, select(v < 1.f, v, float4(1.f)), float4(0.f));
    return uint4(bounded*m + .5f);
}
[ForceInline]
uint4 rgba8(float4 v) {
    uint4 q = quantize(v,255.f);
    return uint4(min(q.rgb,q.aaa),q.a);
}
float4 halfPrecision(float4 v) {
    v = clamp(v,-65504.f,65504.f);
#ifdef RM_CPU
    return f16tof32(f32tof16(v));
#else
    // Pack pairs using 32-bit words even on devices without shaderFloat16.
    return float4(unpackHalf2x16(packHalf2x16(v.xy)),unpackHalf2x16(packHalf2x16(v.zw)));
#endif
}
[ForceInline]
float4 storePrecision(float4 v, int d) {
    if (d == 4) return v;
    if (d == 3) return halfPrecision(v);
    float m = d == 1 ? 255.f : 65535.f;
    return float4(quantize(v,m)) / m;
}
float decodeChannel(float x, int space) {
    if (space == 1) return x <= .04045f ? x/12.92f : pow((x+.055f)/1.055f,2.4f);
    if (space == 3) return x < .081f ? x/4.5f : pow((x+.099f)/1.099f,1.f/.45f);
    return x;
}
float encodeChannel(float x, int space) {
    if (space == 1) return x <= .0031308f ? 12.92f*x : 1.055f*pow(x,1.f/2.4f)-.055f;
    if (space == 3) return x < .018f ? 4.5f*x : 1.099f*pow(x,.45f)-.099f;
    return x;
}
float4 convertPixel(float4 a, int src, int dst, int depth) {
    if (a.a <= 0.f) return 0.f;
    if (src == dst && depth == 4) return a;
    float3 v = a.rgb/a.a;
    if (src != dst) {
        v = float3(decodeChannel(v.r,src),decodeChannel(v.g,src),decodeChannel(v.b,src));
        if (src == 4) v = mul(float3x3(1.70505154f,-.62179068f,-.08325840f,
            -.13025714f,1.14080269f,-.01054853f,-.02400328f,-.12896898f,1.15297175f),v);
        if (dst == 4) v = mul(float3x3(.61309740f,.33952315f,.04737945f,
            .07019372f,.91635388f,.01345240f,.02061559f,.10956977f,.86981463f),v);
        v = float3(encodeChannel(v.r,dst),encodeChannel(v.g,dst),encodeChannel(v.b,dst));
    }
    float4 q = storePrecision(float4(v,a.a),depth);
    return float4(q.rgb*q.a,q.a);
}
