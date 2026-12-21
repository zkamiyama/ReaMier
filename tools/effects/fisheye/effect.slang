// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_fisheye(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float2 d=uv-a.xy;
    float r=length(d*size)/size.y;
    {
        float k=r>0.f?atan(r*a.z)/(r*a.z):1.f;
        return sampleFX(a.xy+d*k,int(a.w));
    }
}
