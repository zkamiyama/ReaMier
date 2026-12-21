// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_color_balance(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    float t = saturate(y);
    float shift = lerp(lerp(a.x,a.y,t),lerp(a.y,a.z,t),t);
    x += float3(1.f,0.f,-1.f)*shift*a.w;
    return x;
}
