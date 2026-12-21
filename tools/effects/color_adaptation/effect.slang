// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_color_adaptation(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    if(src.a<=0.f) return src;
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    float3 w=lumaWeights(space);
    float y=dot(w,x);
    {
        // Bradford adaptation in XYZ, using the current RGB primaries.
        float3x3 toXYZ=float3x3(.4124564f,.3575761f,.1804375f,.2126729f,.7151522f,.072175f,.0193339f,.119192f,.9503041f);
        float3x3 fromXYZ=float3x3(3.2404542f,-1.5371385f,-.4985314f,-.969266f,1.8760108f,.041556f,.0556434f,-.2040259f,1.0572252f);
        if(space==4) {
            toXYZ=float3x3(.662454f,.134004f,.156188f,.272229f,.674082f,.05369f,-.005575f,.004061f,1.010339f);
            fromXYZ=float3x3(1.641023f,-.324803f,-.236425f,-.663663f,1.615332f,.016756f,.011722f,-.008284f,.988395f);
        }
        float3x3 cone=float3x3(.8951f,.2664f,-.1614f,-.7502f,1.7135f,.0367f,.0389f,-.0685f,1.0296f);
        float3x3 invCone=float3x3(.986993f,-.147054f,.159963f,.432305f,.51836f,.049291f,-.008529f,.040043f,.968487f);
        float3 origin=mul(cone,a.xyz);
        if(all(origin>1e-5f)) x=mul(fromXYZ,mul(invCone,mul(cone,mul(toXYZ,x))*mul(cone,gridColor(1))/origin));
    }
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}
