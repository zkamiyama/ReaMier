// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_four_color_gradient(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        uv=pow(uv,float2(control(13),control(14)));
        float3 top=lerp(a.xyz,float3(a.w,b.xy),uv.x);
        float3 bottom=lerp(float3(b.zw,c.x),c.yzw,uv.x);
        return blend(src,float4(lerp(top,bottom,uv.y),1.f),e.x);
    }
}
