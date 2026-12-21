// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_vibrance(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    float high = max(x.r,max(x.g,x.b));
    float low = min(x.r,min(x.g,x.b));
    x += (x-y)*a.x*(1.f-saturate((high-low)/max(high,.00001f)));
    return x;
}
