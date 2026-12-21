// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_lens(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float t=saturate(r/a.z);
        float f=(1.f-t)*(1.f-t);
        if(b.x==1.f) f=sqrt(max(0.f,1.f-t*t));
        if(b.x==2.f) f=1.f-smoothstep(.95f,1.f,t);
        if(b.x==3.f) f=-min(16.f,r*r/(a.z*a.z));
        q-=(uv-a.xy)*a.w*f;
        edge=int(b.y);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
