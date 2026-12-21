// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_spotlight(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float mask=1.f-smoothstep(1.f-a.w,1.f,r/a.z);
        src.rgb*=.2f+mask*b.x*b.yzw*2.f;
        return src;
    }
}
