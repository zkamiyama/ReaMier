// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_radial_blur(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    int r=int(a.x);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        float4 sum=0.f;
        float2 d=(uv-a.xy)*dimensions();
        for(int i=0;i<int(a.w);++i) {
            float t=float(i)/(a.w-1.f);
            float2 v=turn(d,(t-.5f)*a.z*tauFX/360.f);
            sum+=sampleFX(a.xy+v/dimensions(),int(b.x));
        }
        return sum/a.w;
    }
}
