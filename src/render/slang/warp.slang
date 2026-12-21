// SPDX-License-Identifier: GPL-3.0-or-later
float detFX(float2 a,float2 b) { return a.x*b.y-a.y*b.x; }
// Map the unit square to a quadrilateral, or solve its inverse at the output pixel.
float2 pinFX(float2 uv,float4 a,float4 b,bool forward) {
    float2 dx=a.zw-b.xy,dy=b.zw-b.xy,diff=a.xy-a.zw+b.xy-b.zw;
    float det=signedFloor(detFX(dx,dy));
    float2 g=float2(detFX(diff,dy),detFX(dx,diff))/det;
    float2 u=a.zw*(1.f+g.x)-a.xy,v=b.zw*(1.f+g.y)-a.xy;
    if(!forward) return (a.xy+u*uv.x+v*uv.y)/signedFloor(1.f+dot(g,uv));
    u-=uv*g.x; v-=uv*g.y;
    return float2(detFX(uv-a.xy,v),detFX(u,uv-a.xy))/signedFloor(detFX(u,v));
}
float cubicFX(float t,float a,float b) { return 3.f*t*(1.f-t)*lerp(a,b,t); }
