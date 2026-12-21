// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_noise(int2 xy,float4 center) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        uint n = uint(xy.x)+uint(xy.y)*uint(size.x)+uint(a.y)*2654435761u+uint(int(floor(secondsFX()*a.w)))*2246822519u;
        float3 noise = float3(grain(n),grain(n^1234567u),grain(n^891011u));
        if(b.x==2.f) {
            float alpha=saturate(center.a+noise.x*a.x);
            if(center.a>0.f) center.rgb*=alpha/center.a;
            center.a=alpha;
        } else if(b.x==3.f && center.a>0.f) {
            float3 col=center.rgb/center.a;
            float light=.5f*(max(col.r,max(col.g,col.b))+min(col.r,min(col.g,col.b)));
            float3 axis=float3(.577350269f);
            float angle=noise.x*a.x*tauFX;
            float3 hue=col*cos(angle)+cross(axis,col)*sin(angle)+axis*dot(col,axis)*(1.f-cos(angle));
            center.rgb=(light+noise.y*a.x+(hue-light)*(1.f+noise.z*a.x))*center.a;
        } else {
            float scale=b.x==1.f ? sqrt(saturate(grayFX(center)/max(center.a,.00001f))) : 1.f;
            center.rgb+=lerp(noise.xxx,noise,a.z)*a.x*center.a*scale;
        }
    }
    return center;
}
