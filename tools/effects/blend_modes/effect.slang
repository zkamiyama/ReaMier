// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_blend_modes(int2 xy,float4 src) {
    float4 a=control4(0);
    float3 x=straightFX(src),w=lumaWeights(p.in_space);
    float4 bg=mapFX(xy,a.x>0.f);
    float3 y=straightFX(bg),v=x*y;
    if(a.y==1.f) v=x+y-x*y;
    if(a.y==2.f) v=select(y<.5f,2.f*x*y,1.f-2.f*(1.f-x)*(1.f-y));
    if(a.y==3.f) v=x+y;
    if(a.y==4.f) v=abs(x-y);
    if(a.y==5.f) v=min(x,y);
    return blend(src,over(patternFX(lerp(x,v,bg.a),src.a),bg),a.z);
}
