// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_split(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float2 axis=dirFX(a.z);
        float side=dot(d*size.y,axis);
        if(abs(side)<b.x*.5f) return 0.f;
        q-=axis*sign(side)*(a.w+b.x*.5f)/size; edge=int(b.y);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
