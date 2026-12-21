// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_blue_noise(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        // Suppress low frequencies by subtracting a local low-pass field.
        float mean=0.f;
        for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++) mean+=hashFX(xy+int2(i,j),uint(a.x));
        float v=saturate(.5f+hashFX(xy,uint(a.x))-mean/9.f);
        return blend(src,float4(v,v,v,1.f),a.y);
    }
}
