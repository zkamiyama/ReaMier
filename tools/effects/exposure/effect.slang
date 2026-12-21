// SPDX-License-Identifier: GPL-3.0-or-later
float3 effect_exposure(float3 x,float4 a,float4 b,float alpha,float3 w) {
    x = signedPower(x*exp2(a.x)+a.y,1.f/a.z);
    return x;
}
