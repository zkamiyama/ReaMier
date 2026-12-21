// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_tile(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        q=turn((uv-.5f)*size,b.y*tauFX/360.f)/size*a.xy+.5f+a.zw;
        edge=b.x==1.f ? 3 : 2;
        if(b.x==2.f) {
            float2 spacing=float2(1.f,1.73205081f);
            float2 u=(frac(q/spacing+.5f)-.5f)*spacing,v=(frac(q/spacing)-.5f)*spacing;
            q=.5f+.85f*(dot(u,u)<dot(v,v)?u:v);
        }
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
