// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_color_replace(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float mask = 1.f-smoothstep(b.z,b.z+b.w,length(x-a.xyz));
    x = lerp(x,float3(a.w,b.xy),mask);
    return x;
}
