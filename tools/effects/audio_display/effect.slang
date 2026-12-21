// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_audio_display(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        int bands=p.parameter_span.y-6;
        float index=uv.x*float(bands-1);
        int i=min(bands-2,int(index));
        float val=lerp(control(6+i),control(7+i),frac(index));
        int column=min(bands-1,int(uv.x*float(bands)));
        float f=a.x==0.f ? glowLine(abs(uv.y-.5f+val*a.y)*size.y,a.z*.5f)
                          : float(1.f-uv.y<=abs(control(6+column))*a.y);
        return over(patternFX(float3(a.w,b.xy),f),src);
    }
}
