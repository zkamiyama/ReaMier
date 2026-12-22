// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef RM_CPU
// fit input only. Width and height are multiples of 16; texels are
// uploaded in raster order without padding. NV12 UV stays interleaved.
float yuvByte(int byteOffset) {
    return float((raw[byteOffset >> 2] >> ((byteOffset & 3)*8)) & 255u);
}
float2 uv420(int x,int y,bool nv12) {
    int plane = p.source_size.x * p.source_size.y;
    int i = y*(p.source_size.x/2)+x;
    if (nv12) return float2(yuvByte(plane+i*2),yuvByte(plane+i*2+1));
    return float2(yuvByte(plane+i),yuvByte(plane+plane/4+i));
}
float4 yuv420Pixel(int2 xy) {
    bool full=(p.parameter_span.w&1)!=0, hd=(p.parameter_span.w&2)!=0, nv12=(p.parameter_span.w&4)!=0;
    int cx=xy.x/2;
    int cy=xy.y/2;
    // Same-size RGB destination for the certified centered metadata:
    // share a horizontal pair and reconstruct vertically at quarter-pixel
    // locations with B=0/C=0.6 cubic. Left/top-left are rejected by the reader.
    int last=p.source_size.y/2-1;
    int d=(xy.y&1)!=0?1:-1;
    float2 uv=.871875f*uv420(cx,cy,nv12) +
              .240625f*uv420(cx,clamp(cy+d,0,last),nv12) -
              .084375f*uv420(cx,clamp(cy-d,0,last),nv12) -
              .028125f*uv420(cx,clamp(cy+2*d,0,last),nv12);
    uv=clamp(floor(uv+.5f),0.f,255.f);
    float y=yuvByte(xy.y*p.source_size.x+xy.x);
    float yy=full?y:((y-16.f)*255.f/219.f)-2.f;
    float2 c=(uv-128.f)*(full?1.f:(255.f/224.f));
    float4 k=hd?float4(1.5748f,.187324f,.468124f,1.8556f)
               :float4(1.402f,.344136f,.714136f,1.772f);
    float3 rgb=float3(yy+k.x*c.y,yy-k.y*c.x-k.z*c.y,yy+k.w*c.x);
    // Preserve the legacy source's clipped 8-bit encoded boundary before
    // existing fit interpolation, primaries/working-space handling and effects.
    return float4(clamp(floor(rgb+.5f),0.f,255.f)/255.f,1.f);
}
#endif
