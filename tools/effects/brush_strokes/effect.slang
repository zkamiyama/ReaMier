// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_brush_strokes(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        float2 dir=dirFX(a.y+35.f*grain(uint(xy.x/5+xy.y/5*7919)+uint(a.z)));
        float4 sum=0.f;
        for(int j=-int(a.x);j<=int(a.x);++j) sum+=spatialBilinear(float2(xy)+dir*float(j),true);
        return blend(src,sum/(2.f*a.x+1.f),a.w);
    }
}
