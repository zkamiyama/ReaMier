// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_polar_coordinates(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float phase=a.w/360.f;
        if(b.x==0.f) q=float2(frac(phaseFX(d)/tauFX+.5f-phase),r/a.z);
        else q=a.xy+dirFX((uv.x+phase-.5f)*360.f)*uv.y*a.z*size.y/size;
        mix=b.y; edge=int(b.z);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
