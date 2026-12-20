// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_ids.slang"

// Kernels use straight, scene-linear RGB in the working primaries. Transfer
// functions are applied only at entry and exit; no gamut mapping takes place.
float3 lumaWeights(int space) {
    return space == 4 ? float3(.27222872f,.67408177f,.05368952f)
                      : float3(.2126f,.7152f,.0722f);
}
float3 signedPower(float3 x, float exponent) {
    return select(x < 0.f,-1.f,1.f) * pow(abs(x),float3(exponent));
}
float swizzleChannel(float3 rgb, float alpha, float luma, int channel) {
    if (channel < 3) return rgb[channel];
    if (channel == 3) return alpha;
    if (channel == 4) return luma;
    return channel == 6 ? 1.f : 0.f;
}
float4 standalonePoint(float4 v, int id, int space, float4 a, float4 b) {
    // Don't divide a transparent pixel by zero or erase additive RGB.
    // All effects in this catalog leave coverage unchanged.
    if (v.a <= 0.f) return v;
    float3 x = v.rgb/v.a;
    x = float3(decodeChannel(x.r,space),decodeChannel(x.g,space),decodeChannel(x.b,space));
    float3 w = lumaWeights(space);
    float y = dot(x,w);
    if (id == RM_POINT_EXPOSURE) {
        x = signedPower(x*exp2(a.x)+a.y,1.f/a.z);
    } else if (id == RM_POINT_CONTRAST) {
        x = (x-a.y)*a.x+a.y;
    } else if (id == RM_POINT_LEVELS) {
        float3 q = (x-a.x)/max(a.y-a.x,.000001f);
        x = a.z + (a.w-a.z)*signedPower(q,1.f/b.x);
    } else if (id == RM_POINT_SATURATION) {
        x = y + a.x*(x-y);
    } else if (id == RM_POINT_HUE_ROTATE) {
        // Rodrigues rotation about the neutral axis with luma restored by a
        // neutral offset. At +120 degrees, RGB cycles before luma restore.
        float angle = a.x*.01745329251994329577f;
        float3 axis = .57735026918962576451f;
        float c = cos(angle), s = sin(angle);
        x = x*c + cross(axis,x)*s + axis*dot(axis,x)*(1.f-c);
        x += y-dot(x,w);
    } else if (id == RM_POINT_RGB_GAIN) {
        x *= a.xyz;
    } else if (id == RM_POINT_TINT) {
        float3 lo = a.xyz, hi = float3(a.w,b.x,b.y);
        x = x + b.z*(lo+(hi-lo)*y-x);
    } else if (id == RM_POINT_INVERT) {
        int channel = int(a.x);
        float3 delta = (1.f-2.f*x)*a.y;
        if (channel == 0) x += delta;
        else x[channel-1] += delta[channel-1];
    } else if (id == RM_POINT_CHANNEL_SWIZZLE) {
        x = float3(swizzleChannel(x,v.a,y,int(a.x)),swizzleChannel(x,v.a,y,int(a.y)),
                   swizzleChannel(x,v.a,y,int(a.z)));
    } else if (id == RM_POINT_THRESHOLD) {
        float z = y >= a.x ? 1.f : 0.f;
        if (a.y > 0.f) {
            float t = clamp((y-a.x)/a.y+.5f,0.f,1.f);
            z = t*t*(3.f-2.f*t);
        }
        x = z;
    } else if (id == RM_POINT_POSTERIZE) {
        float bins = a.x-1.f;
        x = floor(clamp(x,0.f,1.f)*bins+.5f)/bins;
    } else if (id == RM_POINT_FILL) {
        x = lerp(x,a.xyz,a.w);
    } else if (id == RM_POINT_MONOCHROME) {
        x = lerp(x,y*a.xyz,a.w);
    } else if (id == RM_POINT_COLOR_REPLACE) {
        float mask = 1.f-smoothstep(b.z,b.z+b.w,length(x-a.xyz));
        x = lerp(x,float3(a.w,b.xy),mask);
    } else if (id == RM_POINT_LEAVE_COLOR) {
        x = lerp(x,float3(y),smoothstep(a.w,a.w+b.x,length(x-a.xyz)));
    } else if (id == RM_POINT_COLOR_OFFSET) {
        x += a.xyz;
    } else if (id == RM_POINT_VIBRANCE) {
        float high = max(x.r,max(x.g,x.b));
        float low = min(x.r,min(x.g,x.b));
        x += (x-y)*a.x*(1.f-saturate((high-low)/max(high,.00001f)));
    } else if (id == RM_POINT_PHOTO_FILTER) {
        x *= lerp(float3(1.f),a.xyz,a.w);
    } else if (id == RM_POINT_COLOR_BALANCE) {
        float t = saturate(y);
        float shift = lerp(lerp(a.x,a.y,t),lerp(a.y,a.z,t),t);
        x += float3(1.f,0.f,-1.f)*shift*a.w;
    } else if (id == RM_POINT_THREE_TONE) {
        float3 hi = float3(a.w,b.xy);
        float3 tone = y < .5f ? a.xyz*(2.f*y) : lerp(a.xyz,hi,2.f*y-1.f);
        x = lerp(x,tone,b.z);
    } else if (id == RM_POINT_SOLARIZE) {
        x = lerp(x,select(x>=a.x,1.f-x,x),a.y);
    } else if (id == RM_POINT_CHANNEL_GAMMA) {
        x = sign(x)*pow(abs(x),1.f/a.xyz);
    } else if (id == RM_POINT_BLACK_AND_WHITE) {
        x = dot(x,a.xyz);
    }
    x = float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space));
    return float4(x*v.a,v.a);
}
