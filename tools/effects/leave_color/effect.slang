// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_leave_color(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    x = lerp(x,float3(y),smoothstep(a.w,a.w+b.x,length(x-a.xyz)));
    return x;
}
