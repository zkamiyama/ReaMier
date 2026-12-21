// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_bezier_warp(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        q.x-=lerp(cubicFX(uv.y,b.x,b.y),cubicFX(uv.y,b.z,b.w),uv.x);
        q.y-=lerp(cubicFX(uv.x,a.x,a.y),cubicFX(uv.x,a.z,a.w),uv.y);
        edge=int(c.x);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
