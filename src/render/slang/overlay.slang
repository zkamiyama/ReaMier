// SPDX-License-Identifier: GPL-3.0-or-later
// Only the final Vulkan preview pass binds the selected stage to B.
float4 previewOverlay(float4 displayPixel,int2 xy,int i) {
    int mode=p.parameter_span.z;
    if(mode==0) return displayPixel;
    if(mode==5) {
        int blocks=(int(p.canvas.x)+7)/8;
        float2 d=readB((xy.y/8)*blocks+xy.x/8).xy;
        float2 r=float2(xy%8)-float2(3.f);
        float2 tip=d*min(1.f,3.f/max(length(d),.001f));
        float t=saturate(dot(r,tip)/max(dot(tip,tip),.001f));
        if(length(r-tip*t)<.65f && any(d!=0.f))
            return t>.8f?float4(1.f,.65f,0.f,1.f):float4(0.f,1.f,1.f,1.f);
        return displayPixel;
    }
    float4 v=readB(i);
    if(mode==6) return packageOverlay(p.parameter_span.w,displayPixel,v,xy);
    if(mode==1) return float4(float3(saturate(v.a)),1.f);
    if(mode==2) {
        if(v.a>0.f && (any(v.rgb>v.a) || any(v.rgb<0.f)) && ((xy.x+xy.y)&7)<4)
            return float4(1.f,0.f,.25f,1.f);
    }
    if(mode==3) {
        int width=int(p.canvas.x);
        float dx=abs(v.a-readB(i+(xy.x+1<width?1:0)).a);
        float dy=abs(v.a-readB(i+(xy.y+1<int(p.canvas.y)?width:0)).a);
        if(max(dx,dy)>.01f) return float4(0.f,1.f,1.f,1.f);
    }
    if(mode==4 && xy.x<64 && xy.y<32) {
        // Bounded work independent of source resolution. One column per bin.
        int w=int(p.canvas.x),h=int(p.canvas.y);
        int bins=min(w,64),rows=min(h,32);
        int hits=0;
        [loop] for(int j=0;j<576;j++) {
            int x=min(w-1,((j%32)*2+1)*w/64);
            int y=min(h-1,((j/32)*2+1)*h/36);
            float4 sampleValue=readB(y*w+x);
            if(sampleValue.a>0.f) {
                float peak=saturate(max(sampleValue.r,max(sampleValue.g,sampleValue.b))/sampleValue.a);
                if(min(bins-1,int(peak*float(bins)))==xy.x) hits++;
            }
        }
        float height=log2(1.f+float(hits))/log2(577.f);
        if(float(rows-xy.y)-.5f<=height*float(rows)) return float4(0.f,1.f,1.f,1.f);
        return float4(.08f,.08f,.08f,1.f);
    }
    return displayPixel;
}
