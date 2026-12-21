// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_block_reveal(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    return hashFX(int2(floor(uv*a.x)),uint(a.z))<a.y ? src : float4(0.f);
}
