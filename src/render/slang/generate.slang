// SPDX-License-Identifier: GPL-3.0-or-later
float glowLine(float d,float width) {
    return 1.f-smoothstep(max(0.f,width-.5f),width+.5f,d);
}
float boltFX(float2 pos,float2 start,float2 end,float width,uint seed,float time,float amount) {
    float2 axis=end-start;
    float len=max(length(axis),.01f);
    float2 v=(pos-start)/len;
    float t=dot(v,axis)/len;
    float offset=fractalFX(float2(t*9.f,0.f),5,time,seed,0,.52f)-.5f;
    float d=abs(detFX(v,axis)-offset*len*amount*(1.f-abs(2.f*t-1.f)));
    return t<0.f || t>1.f ? 0.f : glowLine(d,width*.5f)+.4f*exp(-d/width);
}
float digitFX(float2 q,int digit) {
    const int masks[11]={63,6,91,79,102,109,125,7,127,111,64};
    int bits=masks[clamp(digit,0,10)];
    float2 d=abs(q-.5f);
    int line=q.y<.25f ? 1 : q.y>.75f ? 8 : 64;
    int side=q.x<.5f ? (q.y<.5f?32:16) : (q.y<.5f?2:4);
    bool h=d.x<.36f && (bits&line)!=0 && min(d.y,abs(d.y-.42f))<.041f;
    bool v=d.y<.42f && (bits&side)!=0 && abs(d.x-.36f)<.065f;
    return h || v ? 1.f : 0.f;
}
float captionTap(int2 xy,int2 size) {
    if(any(xy<0) || any(xy>=size)) return 0.f;
    int i=xy.y*size.x+xy.x;
    uint word=uint(control(10+i/3));
    return float((word>>(8*(i%3)))&255u)/255.f;
}
float readoutFX(float2 pos,float4 a,float h) {
    if(p.parameter_span.y>10) {
        int2 size=int2(control(8),control(9));
        float2 uv=(pos-a.zw*dimensions())*(float(size.y)/h)-.5f;
        int2 base=int2(floor(uv));
        float2 f=frac(uv);
        return lerp(lerp(captionTap(base,size),captionTap(base+int2(1,0),size),f.x),
                    lerp(captionTap(base+int2(0,1),size),captionTap(base+1,size),f.x),f.y);
    }
    float2 q=(pos-a.zw*dimensions())/float2(.62f*h,h);
    int col=int(floor(q.x));
    if(q.y<0.f || q.y>=1.f || col<0 || col>10) return 0.f;
    q.x=frac(q.x);
    if(a.x>0.f) {
        if(col==0) return a.y<0.f ? digitFX(q,10) : 0.f;
        if(col>6) return 0.f;
        int value=abs(int(a.y));
        for(int i=col;i<6;++i) value/=10;
        return digitFX(q,value%10);
    }
    if(col%3==2) return abs(q.x-.5f)<.08f && abs(abs(q.y-.5f)-.2f)<.05f ? 1.f : 0.f;
    int fps=max(1,int(round(float(p.source_size.y)*.001f)));
    int frames=int(round(abs(secondsFX())*float(p.source_size.y)*.001f));
    int sec=frames/fps;
    int n=col<2 ? sec/3600 : col<5 ? (sec/60)%60 : col<8 ? sec%60 : frames%fps;
    return digitFX(q,(col%3==0 ? n/10 : n)%10);
}
