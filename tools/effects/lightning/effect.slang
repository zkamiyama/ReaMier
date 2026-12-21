// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_lightning(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 start=a.xy*size,end=a.zw*size;
        float t=time*b.z;
        float value=boltFX(pos,start,end,b.x,uint(b.y),t,b.w);
        for(int i=1;i<=int(c.x);++i) {
            float2 h=randomFX(int2(i,1),uint(b.y));
            float s=h.x;
            float2 axis=end-start;
            float f=fractalFX(float2(s*9.f,0.f),5,t,uint(b.y),0,.52f)-.5f;
            float2 root=lerp(start,end,s)+float2(-axis.y,axis.x)*f*b.w*(1.f-abs(2.f*s-1.f));
            value+=.6f*boltFX(pos,root,root+turn(axis,(h.y-.5f)*3.f)*.27f,b.x*.4f,uint(b.y)+uint(i),t,b.w);
        }
        src.rgb+=c.yzw*value;
        return src;
    }
}
