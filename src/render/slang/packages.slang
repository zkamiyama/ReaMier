// Generated from tools/effects by generate_point_effects.py
// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_invert(float3 x,float4 a,float4 b) {
    int channel=int(a.x);
    float3 delta=(1.f-2.f*x)*a.y;
    if(channel==0) x+=delta;
    else x[channel-1]+=delta[channel-1];
    return x;
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 overlay_invert(float4 displayPixel,float4 stage,int2 xy) {
    if(stage.a<=0.f) return displayPixel;
    float3 v=stage.rgb/stage.a;
    return float4(abs(2.f*v-1.f),1.f);
}
float3 packagePoint(int id,float3 x,float4 a,float4 b) {
    if(id==8) return effect_invert(x,a,b);
    return x;
}
float4 packageOverlay(int id,float4 shown,float4 stage,int2 xy) {
    if(id==8) return overlay_invert(shown,stage,xy);
    return shown;
}
