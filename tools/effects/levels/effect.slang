// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_levels(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float3 q = (x-a.x)/max(a.y-a.x,.000001f);
    x = a.z + (a.w-a.z)*signedPower(q,1.f/b.x);
    return x;
}
