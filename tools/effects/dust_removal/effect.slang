// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_dust_removal(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        int2 d=int2(int(a.x),0);
        float4 avg=.25f*(spatialLoad(xy+d,true)+spatialLoad(xy-d,true)+
                          spatialLoad(xy+d.yx,true)+spatialLoad(xy-d.yx,true));
        return abs(grayFX(avg)-grayFX(src))>a.y ? blend(src,avg,a.z) : src;
    }
}
