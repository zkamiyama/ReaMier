// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_cartoon(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        float4 avg=spatialAverage(xy,int(a.x),int(a.x),true,0.f);
        if(avg.a>0.f) avg.rgb=floor(avg.rgb/avg.a*(a.y-1.f)+.500001f)*avg.a/(a.y-1.f);
        avg.rgb*=1.f-saturate(spatialSobel(xy,true)*a.z);
        return blend(src,avg,a.w);
    }
}
