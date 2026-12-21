// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_fractal(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 z=d*3.f/(size.y*a.z);
        float2 constant=b.xy;
        if(a.w==0.f) { constant=z-float2(.5f,0.f); z=0.f; }
        int j=0;
        for(;j<int(b.z) && dot(z,z)<4.f;++j) z=float2(z.x*z.x-z.y*z.y,2.f*z.x*z.y)+constant;
        float t=float(j)/b.z;
        return float4(j==int(b.z)?float3(0.f):.5f+.5f*cos(float3(0,2,4)+t*20.f),1.f);
    }
}
