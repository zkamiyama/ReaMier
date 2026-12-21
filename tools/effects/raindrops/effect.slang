// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_raindrops(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 q=pos*a.x/size.y;
        int2 cell=int2(floor(q));
        float2 delta=frac(q)-.5f;
        float age=frac(time*a.y+hashFX(cell,uint(a.z)));
        float t=length(delta);
        float amp=sin((t-age*.5f)*42.f)*saturate(1.f-t*2.f)*(1.f-age);
        return spatialBilinear(float2(xy)+delta*amp*a.w*4.f,true);
    }
}
