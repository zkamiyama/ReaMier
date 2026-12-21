// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_kaleidoscope(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float wedge=tauFX/a.z;
        float phi=abs(frac((phaseFX(d)+a.w*tauFX/360.f)/wedge+.5f)-.5f)*wedge;
        q=.5f+turn(float2(r*b.x/6.f,0),phi)*size.y/size; edge=3;
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
