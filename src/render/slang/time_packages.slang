// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_accumulation(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return lerp(z,y,p.amount);
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_adaptive_motion_blur(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return timeBlur(xy,x,a.w,false);
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_echo(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return lerp(z,y,p.amount);
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_flow_interpolation(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    float2 d=timeVector(xy);
    float2 q=float2(xy);
    return lerp(timeSample(q-a.w*d,false),timeSample(q+(1.f-a.w)*d,true),a.w);
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_frame_difference(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return float4(abs(x.rgb-y.rgb),max(x.a,y.a));
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_frame_hold(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return y;
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_motion_smear(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return timeBlur(xy,x,a.w,true);
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_motion_trail(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return z+y*(1.f-z.a)*p.amount;
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_optical_distortion(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return timeSample(float2(xy)+a.w*timeVector(xy),false);
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_rolling_shutter(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    float t=float(xy.y)/max(1.f,p.canvas.y-1.f);
    return int(floor(t*a.z+.5f))==p.bounds.x ? y : z;
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_stabilization(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    float4 field=readMask(0);
    float2 q=float2(xy);
    float2 r=q-(4.f*float2((int2(p.canvas)+7)/8)-.5f);
    float2 d=field.xy+field.z*r+field.w*float2(-r.y,r.x);
    return timeSample(q-a.w*d,false);
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_temporal_denoise(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    float2 d=(float2(timeY(y),timeY(z))-timeY(x))/a.z;
    float2 w=exp(-.5f*d*d);
    return (x+y*w.x+z*w.y)/(1.f+w.x+w.y);
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_temporal_luma_key(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return abs(timeY(x)-timeY(y))<=a.z?float4(0.f):x;
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_temporal_median(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return clamp(z,min(x,y),max(x,y));
}
// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_time_displacement(int2 xy,float4 x,float4 y,float4 z,float4 a) {
    return int(floor(saturate(timeY(x))*a.z+.5f))==p.bounds.x ? y : z;
}
float4 packageTime(int id,int2 xy,float4 x,float4 y,float4 z,float4 a) {
    if(id==172) return effect_accumulation(xy,x,y,z,a);
    if(id==176) return effect_adaptive_motion_blur(xy,x,y,z,a);
    if(id==169) return effect_echo(xy,x,y,z,a);
    if(id==177) return effect_flow_interpolation(xy,x,y,z,a);
    if(id==178) return effect_frame_difference(xy,x,y,z,a);
    if(id==173) return effect_frame_hold(xy,x,y,z,a);
    if(id==181) return effect_motion_smear(xy,x,y,z,a);
    if(id==171) return effect_motion_trail(xy,x,y,z,a);
    if(id==182) return effect_optical_distortion(xy,x,y,z,a);
    if(id==183) return effect_rolling_shutter(xy,x,y,z,a);
    if(id==180) return effect_stabilization(xy,x,y,z,a);
    if(id==174) return effect_temporal_denoise(xy,x,y,z,a);
    if(id==179) return effect_temporal_luma_key(xy,x,y,z,a);
    if(id==170) return effect_temporal_median(xy,x,y,z,a);
    if(id==175) return effect_time_displacement(xy,x,y,z,a);
    return x;
}
