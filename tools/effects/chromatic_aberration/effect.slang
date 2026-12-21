// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_chromatic_aberration(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float2 d=uv-a.xy;
    float r=length(d*size)/size.y;
    {
        float red=straightFX(sampleFX(uv+d*a.z,int(a.w))).r;
        float blue=straightFX(sampleFX(uv-d*a.z,int(a.w))).b;
        return float4(red*src.a,src.g,blue*src.a,src.a);
    }
}
