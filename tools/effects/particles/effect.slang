// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_particles(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float value=0.f;
        float3 tintSum=float3(0.f);
        for(int i=0;i<int(a.z);++i) {
            float2 h=randomFX(int2(i,0),uint(a.w));
            float age=frac(time*b.x/c.w+h.x);
            float2 delta=turn(float2(0.f,-1.f),h.y*tauFX)*b.z*age*c.w;
            delta.y+=b.y*age*age*c.w*c.w*.5f;
            float2 diff=d-delta*size.y;
            float2 profile=float2(1.f,1.f-age);
            float3 tint=c.xyz;
            if(p.parameter_span.y>13) tint=stopSample(13,8,age,profile);
            float width=b.w*profile.x;
            if(width<=0.f) continue;
            float t=length(diff)/width;
            float f=glowLine(length(diff),width);
            if(e.x==1.f) f=1.f/(1.f+t*t);
            if(e.x==2.f) f=glowLine(abs(t-1.f)*width,1.f);
            if(e.x==3.f) f=exp(-min(abs(diff.x),abs(diff.y))-.25f*t);
            value+=f*profile.y;
            tintSum+=tint*(f*profile.y);
        }
        float3 color=value>0.f && p.parameter_span.y>13 ? tintSum/max(value,1e-20f) : c.xyz;
        if(e.x==1.f) value=smoothstep(.36f,.6f,value);
        return over(patternFX(color,saturate(value)),src);
    }
}
