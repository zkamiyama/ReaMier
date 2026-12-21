// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_shape_stroke(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        float2 q=2.f*(uv-a.xy)/a.zw;
        float arc=tauFX/b.x;
        float angle=phaseFX(q);
        float dist=length(q)*cos(angle-arc*floor(.5f+angle/arc))-cos(.5f*arc);
        float px=min(a.z*dimensions().x,a.w*dimensions().y)*.5f;
        int firstWord=9;
        if(p.parameter_span.y>firstWord) {
            float2 scale=.5f*a.zw*dimensions();
            float2 prev=(control4(p.parameter_span.y-2).xy-q)*scale;
            float nearest=1e30f;
            bool filled=false;
            [loop] for(int n=firstWord;n<p.parameter_span.y;n+=2) {
                float2 nextPoint=(control4(n).xy-q)*scale;
                float2 edge=nextPoint-prev;
                float2 delta=prev+edge*saturate(-dot(prev,edge)/max(dot(edge,edge),1e-12f));
                nearest=min(nearest,dot(delta,delta));
                if((prev.y>0.f)!=(nextPoint.y>0.f)) {
                    if(prev.x-edge.x*prev.y/edge.y>0.f) filled=!filled;
                }
                prev=nextPoint;
            }
            px=1.f;
            dist=(filled?-1.f:1.f)*sqrt(nearest);
        }
        float coverage=saturate(.5f+c.x*.5f-abs(dist)*px);
        return over(patternFX(b.yzw,coverage),src);
    }
    float2 q=pos/a.x;
    float v=0.f,amount=a.z;
    return blend(src,float4(v,v,v,1.f),amount);
}
