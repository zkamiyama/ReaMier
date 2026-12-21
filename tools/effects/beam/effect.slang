// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_beam(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float dist=segmentFX(pos,a.xy*size,a.zw*size);
        float2 axis=(a.zw-a.xy)*size;
        float2 profile=float2(1.f);
        float3 tint=b.yzw;
        if(p.parameter_span.y>9)
            tint=stopSample(9,8,dot(pos-a.xy*size,axis)/max(dot(axis,axis),1e-12f),profile);
        float width=b.x*profile.x;
        if(width<=0.f) return src;
        float alpha=glowLine(dist,width*.5f);
        return over(float4(tint*(alpha+c.x*exp(-dist/width)),alpha)*profile.y,src);
    }
}
