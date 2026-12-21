// SPDX-License-Identifier: GPL-3.0-or-later
float3 straightFX(float4 s) { return s.a>0.f ? s.rgb/s.a : float3(0.f); }
float rangeFX(float x,float lo,float hi) {
    return lo==hi ? step(lo,x) : saturate((x-lo)/(hi-lo));
}
float3 gridColor(int i) { return control4(3*i).xyz; }
float4 extremeFX(int2 xy,int r,bool high) {
    float4 best=spatialLoad(xy,true);
    for(int j=-r;j<=r;++j) for(int i=-r;i<=r;++i) {
        float4 tap=spatialLoad(xy+int2(i,j),true);
        if(high ? tap.a>best.a : tap.a<best.a) best=tap;
    }
    return best;
}
float3 meshValue(float2 uv,int fixedCount,int components) {
    bool custom=p.parameter_span.y>fixedCount;
    int2 dims=custom ? int2(control4(fixedCount).xy) : int2(3,3);
    float2 pos=saturate(uv)*float2(dims-1);
    int2 cell=min(int2(pos),dims-2);
    float2 t=pos-float2(cell);
    int base=(custom ? fixedCount+2 : 0)+(cell.y*dims.x+cell.x)*components;
    int below=base+dims.x*components;
    float3 top=lerp(control4(base).xyz,control4(base+components).xyz,t.x);
    float3 bottom=lerp(control4(below).xyz,control4(below+components).xyz,t.x);
    return lerp(top,bottom,t.y);
}
