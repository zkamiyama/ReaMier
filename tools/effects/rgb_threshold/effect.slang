// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_rgb_threshold(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        src.rgb=lerp(src.rgb,step(a.xyz*src.a,src.rgb)*src.a,a.w);
        return src;
    }
}
