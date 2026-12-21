// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_gradient_mesh(int2 xy,float4 src) {
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        float3 v=meshValue(uv,28,3);
        return blend(src,float4(v,1.f),control(27));
    }
}
