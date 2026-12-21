// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_channel_swizzle(float3 x,float4 a,float4 b,float alpha,float3 w) {
    float y=dot(x,w);
    x = float3(swizzleChannel(x,alpha,y,int(a.x)),swizzleChannel(x,alpha,y,int(a.y)),
               swizzleChannel(x,alpha,y,int(a.z)));
    return x;
}
