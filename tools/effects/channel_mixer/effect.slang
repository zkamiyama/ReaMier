// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_channel_mixer(int2 xy,float4 src) {
    float4 a=control4(0);
    if(src.a<=0.f) return src;
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    {
        x=float3(dot(x,a.xyz),dot(x,gridColor(1)),dot(x,gridColor(2)));
    }
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}
