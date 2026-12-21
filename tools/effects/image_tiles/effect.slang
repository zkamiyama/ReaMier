// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_image_tiles(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 q=uv*a.x;
        int2 cell=int2(floor(q));
        float2 rel=frac(q)-.5f;
        float2 h=randomFX(cell,uint(a.z));
        if(a.w==0.f) {
            float rad=length(rel)*2.f;
            if(rad>1.f) return 0.f;
            float4 ball=sampleFX((float2(cell)+.5f)/a.x,0);
            ball.rgb*=sqrt(max(0.f,1.f-rad*rad));
            return ball;
        }
        if(a.w==1.f) {
            float4 piece=0.f;
            for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i) {
                int2 n=cell+int2(i,j);
                float2 shift=(randomFX(n,uint(a.z))-.5f)*a.y*1.8f;
                float2 local=turn(q-float2(n)-.5f-shift,b.x*a.y*tauFX/360.f);
                if(all(abs(local)<.5f)) piece=sampleFX((float2(n)+.5f+local)/a.x,1);
            }
            return piece;
        }
        rel.x/=signedFloor(cos(a.y*tauFX*(h.x+.5f)));
        if(abs(rel.x)>.5f) return 0.f;
        return sampleFX((float2(cell)+.5f+rel)/a.x,0);
    }
}
