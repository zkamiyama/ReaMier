// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_page_curl(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
        float2 axis=dirFX(a.z);
        float span=dot(abs(axis),size);
        float t=dot(pos-.5f*size,axis)/span+a.x-.5f;
        if(a.x>=1.f || t>a.y) return 0.f;
        if(t>0.f) {
            float u=saturate(t/a.y);
            float arc=atan2(u,sqrt(max(0.f,1.f-u*u)));
            q+=axis*(arc*a.y-t)*span/size;
            light=.4f+.6f*cos(arc);
        }
        edge=1;
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
