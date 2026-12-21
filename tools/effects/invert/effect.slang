// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_invert(float3 x,float4 a,float4 b,float alpha,float3 w) {
    int channel=int(a.x);
    float3 delta=(1.f-2.f*x)*a.y;
    if(channel==0) x+=delta;
    else x[channel-1]+=delta[channel-1];
    return x;
}
