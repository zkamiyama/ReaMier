// SPDX-License-Identifier: GPL-3.0-or-later
// Only the final Vulkan preview pass binds the selected stage to B.
float4 previewOverlay(float4 displayPixel,int2 xy,int i) {
    int mode=p.parameter_span.z;
    if(mode==0) return displayPixel;
    float4 v=readB(i);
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
    return displayPixel;
}
