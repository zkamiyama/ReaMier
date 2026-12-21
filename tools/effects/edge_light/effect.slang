// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_edge_light(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 grad=slopeFX(xy,int(a.x),false);
        float phase=phaseFX(uv-.5f)+tauFX*(b.y+time*b.z);
        src.rgb+=a.yzw*length(grad)*b.x*(.6f+.4f*cos(phase));
        return src;
    }
}
