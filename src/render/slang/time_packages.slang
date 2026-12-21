#include "../../../tools/effects/accumulation/effect.slang"
#include "../../../tools/effects/adaptive_motion_blur/effect.slang"
#include "../../../tools/effects/echo/effect.slang"
#include "../../../tools/effects/flow_interpolation/effect.slang"
#include "../../../tools/effects/frame_difference/effect.slang"
#include "../../../tools/effects/frame_hold/effect.slang"
#include "../../../tools/effects/motion_smear/effect.slang"
#include "../../../tools/effects/motion_trail/effect.slang"
#include "../../../tools/effects/optical_distortion/effect.slang"
#include "../../../tools/effects/rolling_shutter/effect.slang"
#include "../../../tools/effects/stabilization/effect.slang"
#include "../../../tools/effects/temporal_denoise/effect.slang"
#include "../../../tools/effects/temporal_luma_key/effect.slang"
#include "../../../tools/effects/temporal_median/effect.slang"
#include "../../../tools/effects/time_displacement/effect.slang"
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
