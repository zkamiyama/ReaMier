// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_smear(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float dist=segmentFX(pos,a.xy*size,a.zw*size);
        q-=(a.zw-a.xy)*(1.f-smoothstep(0.f,b.x*size.y,dist));
        edge=int(b.y);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
