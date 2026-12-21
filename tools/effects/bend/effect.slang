// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_bend(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float2 axis=(a.zw-a.xy)*size,rel=pos-a.xy*size;
        float t=saturate(dot(rel,axis)/max(dot(axis,axis),.001f));
        q=a.xy+turn(rel,-b.x*t*t*tauFX/360.f)/size; edge=int(b.y);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
