// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_threshold(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    float z = y >= a.x ? 1.f : 0.f;
    if (a.y > 0.f) {
        float t = clamp((y-a.x)/a.y+.5f,0.f,1.f);
        z = t*t*(3.f-2.f*t);
    }
    x = z;
    return x;
}
