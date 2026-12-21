// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_frame_difference(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return float4(abs(x.rgb-y.rgb),max(x.a,y.a));
}
