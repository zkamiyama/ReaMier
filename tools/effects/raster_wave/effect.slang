// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_raster_wave(int2 xy,float4 center) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float2 dir=dirFX(b.y);
        float t=frac(dot(pos,float2(-dir.y,dir.x))/a.y+a.z/360.f+secondsFX()*b.x);
        float wave=b.z==0.f ? sin(tau*t) : b.z==1.f ? 1.f-4.f*abs(t-.5f) :
                   b.z==2.f ? (t<.5f?1.f:-1.f) : 2.f*t-1.f;
        return blend(center,sampleFX(uv+dir*a.x*wave/size,int(b.w)),a.w);
    }
    return center;
}
