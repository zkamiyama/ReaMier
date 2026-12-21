// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_motion_trail(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return z+y*(1.f-z.a)*p.amount;
}
