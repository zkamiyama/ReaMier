// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_flow(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float2 rel=uv-a.zw;
        q+=b.y*((uv-a.xy)*exp(-r*r/(b.x*b.x))-rel*exp(-dot(rel,rel)/(b.x*b.x)));
        edge=int(b.z);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
