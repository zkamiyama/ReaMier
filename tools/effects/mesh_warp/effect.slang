// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_mesh_warp(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float2 d=uv-a.xy;
    float r=length(d*size)/size.y;
    {
        // Inverse displacement grid: no root finding or forward splat holes.
        float2 q=meshValue(uv,19,2).xy;
        return sampleFX(uv+q,int(control(18)));
    }
}
