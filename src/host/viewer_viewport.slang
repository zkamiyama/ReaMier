// SPDX-License-Identifier: GPL-3.0-or-later
// Input is the unmodified display image (float RGB or packed RGBA8).
// Axis maps use signed -1 for background and are supplied by View::source.
[[vk::binding(0,0)]] Texture2D<float4> frame;
[[vk::binding(1,0)]] RWStructuredBuffer<uint> scratch;

struct Viewport {
    uint width;
    uint height;
    uint start;
    uint rows;
    uint bgra;
};
[[vk::push_constant]] ConstantBuffer<Viewport> viewport;

[shader("compute")]
[numthreads(8,8,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    if(tid.x>=viewport.width || tid.y>=viewport.rows)return;
    int u=int(scratch[tid.x]);
    int v=int(scratch[viewport.width+viewport.start+tid.y]);
    uint3 color=uint3(18,20,23);
    if(u>=0 && v>=0) {
        float3 rgb=frame.Load(int3(u,v,0)).rgb;
        color=uint3(round(saturate(rgb)*255.f));
    }
    if(viewport.bgra!=0)color=color.bgr;
    scratch[viewport.width+viewport.height+tid.y*viewport.width+tid.x]=
        color.x | (color.y<<8) | (color.z<<16) | 0xff000000u;
}
