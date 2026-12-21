// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_optical_distortion(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return timeSample(float2(xy)+a.w*timeVector(xy),false);
}
