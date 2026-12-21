// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_voronoi(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    float2 q=pos/a.x;
    float v=0.f,amount=a.z;
    v=cellsFX(q,uint(a.y),0.f).x;
    return blend(src,float4(v,v,v,1.f),amount);
}
