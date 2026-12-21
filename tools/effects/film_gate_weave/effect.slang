// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_film_gate_weave(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float2 d=uv-a.xy;
    float r=length(d*size)/size.y;
    int frame=int(floor(secondsFX()*a.z));
    return sampleFX(uv+(randomFX(int2(frame,0),uint(a.x))*2.f-1.f)*a.y/size,int(a.w));
}
