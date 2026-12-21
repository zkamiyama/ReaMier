// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_lens_flare(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float f=exp(-r*12.f/a.w)+exp(-abs(d.y)*.8f-r*3.f);
        float2 axis=(a.xy-.5f)*size;
        if(p.parameter_span.y>7) {
            float3 light=float3(f);
            for(int i=7;i<p.parameter_span.y;i+=6) {
                float3 ghost=control4(i).xyz;
                float g=length(d+axis*ghost.x)/size.y;
                light+=control4(i+3).xyz*ghost.z*exp(-abs(g-ghost.y*a.w)*180.f);
            }
            src.rgb+=b.xyz*a.z*light;
            return src;
        }
        for(int j=1;j<=5;++j) {
            float g=length(d+axis*(.4f*float(j)))/size.y;
            f+=.18f*exp(-abs(g-.06f*a.w*float(j))*180.f);
        }
        src.rgb+=b.xyz*a.z*f;
        return src;
    }
}
