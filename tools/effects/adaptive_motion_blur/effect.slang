// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_adaptive_motion_blur(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return timeBlur(xy,x,a.w,false);
}
