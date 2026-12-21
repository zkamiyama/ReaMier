// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_crop(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float2 d=uv-a.xy;
    float r=length(d*size)/size.y;
    return all(uv>=a.xy)&&all(uv<=1.f-a.zw)?src:float4(0.f);
}
