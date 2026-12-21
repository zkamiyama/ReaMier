// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_vector_warp(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float2 d=uv-a.xy;
    float r=length(d*size)/size.y;
    {
        float4 map=mapFX(xy,a.x>0.f);
        return sampleFX(uv+straightFX(map).xy*a.y/size,int(a.z));
    }
}
