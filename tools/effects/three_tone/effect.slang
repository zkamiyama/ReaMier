// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_three_tone(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    float3 hi = float3(a.w,b.xy);
    float3 tone = y < .5f ? a.xyz*(2.f*y) : lerp(a.xyz,hi,2.f*y-1.f);
    x = lerp(x,tone,b.z);
    return x;
}
