// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_displacement_map(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float4 map=mapFX(xy,a.z>0.f);
        if(map.a>0.f) {
            float3 rgb=map.rgb/map.a;
            float y=dot(rgb,lumaWeights(p.in_space));
            float2 channels=float2(swizzleChannel(rgb,map.a,y,int(b.x)),swizzleChannel(rgb,map.a,y,int(b.y)));
            q+=(channels*2.f-1.f)*a.xy/size;
        }
        edge=int(a.w);
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
