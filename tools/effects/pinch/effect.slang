// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_pinch(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float2 d=uv-a.xy;
    float r=length(d*size)/size.y;
    return sampleFX(uv+d*a.w*(1.f-smoothstep(0.f,a.z,r)),int(b.x));
}
