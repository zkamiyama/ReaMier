// SPDX-License-Identifier: GPL-3.0-or-later
float4 overlay_invert(float4 displayPixel,float4 stage,int2 xy) {
    if(stage.a<=0.f) return displayPixel;
    float3 v=stage.rgb/stage.a;
    return float4(abs(2.f*v-1.f),1.f);
}
