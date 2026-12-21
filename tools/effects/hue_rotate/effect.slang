// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_hue_rotate(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    // Rodrigues rotation about the neutral axis with luma restored by a
    // neutral offset. At +120 degrees, RGB cycles before luma restore.
    float angle = a.x*.01745329251994329577f;
    float3 axis = .57735026918962576451f;
    float c = cos(angle), s = sin(angle);
    x = x*c + cross(axis,x)*s + axis*dot(axis,x)*(1.f-c);
    x += y-dot(x,w);
    return x;
}
