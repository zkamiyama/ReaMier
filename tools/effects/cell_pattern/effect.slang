// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_cell_pattern(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 cell=cellsFX(pos*a.x/size.y,uint(a.y),time*a.z+a.w);
        float value=b.x==1.f ? exp(-cell.y*24.f) : b.x==2.f ? cell.x : 1.f-saturate(cell.x);
        return float4(value,value,value,1.f);
    }
}
