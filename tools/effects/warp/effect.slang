// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_warp(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float t=uv.x*2.f-1.f;
        float f=a.y==1.f ? sin(t*tauFX+a.z*tauFX) : (1.f-t*t);
        q.y+=a.x*.4f*f*(a.y==2.f ? (uv.y-.5f)*2.f : 1.f);
        edge=int(a.w);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
