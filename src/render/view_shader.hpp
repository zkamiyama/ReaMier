// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "view_glsl.h"
#include <OpenColorIO/OpenColorIO.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
namespace reamier::detail {
// The view kernel has no blend input. Reuse binding 1 for the OCIO RGB cube.
// OCIO generates the sample coordinates, including its axis permutation.
inline bool bind_cube(std::string& code,const std::string& name,unsigned edge,bool nearest) {
    const auto declaration="uniform sampler3D "+name+";";
    const auto pos=code.find(declaration);
    if(pos==std::string::npos) return false;
    code.erase(pos,declaration.size());
    bool found=false;
    for(const auto& prefix:{"texture(","texture3D("}){
        const auto pattern=std::string(prefix)+name+",";
        for(auto at=code.find(pattern);at!=std::string::npos;at=code.find(pattern)){
            code.replace(at,pattern.size(),"reamierCube(");
            found=true;
        }
    }
    if(!found) return false;
    code="const int cubeSize="+std::to_string(edge)+";\n"+R"glsl(
vec3 cubeValue(ivec3 p) {
    p=clamp(p,ivec3(0),ivec3(cubeSize-1));
    int k=3*(p.x+cubeSize*(p.y+cubeSize*p.z));
    return uintBitsToFloat(uvec3(other[k],other[k+1],other[k+2]));
}
vec4 reamierCube(vec3 uv) {
    vec3 p=clamp(uv,0.,1.)*float(cubeSize)-0.5;
)glsl"+(nearest?R"glsl(
    return vec4(cubeValue(ivec3(floor(p+.5))),1.);
)glsl":R"glsl(
    ivec3 lo=ivec3(floor(p));
    vec3 t=fract(p);
    vec3 rgb=vec3(0.);
    for(int z=0;z<2;z++) for(int y=0;y<2;y++) for(int x=0;x<2;x++){
        ivec3 d=ivec3(x,y,z);
        vec3 w=mix(vec3(1.)-t,t,vec3(d));
        rgb+=cubeValue(lo+d)*(w.x*w.y*w.z);
    }
    return vec4(rgb,1.);
)glsl")+"}\n"+code;
    return true;
}
inline std::vector<unsigned> compile_view(const char* function) {
    static const bool initialized=glslang::InitializeProcess();
    if(!initialized) return {};
    std::string source=view_glsl;
    const std::string placeholder="vec4 applyView(vec4 value){return value;}";
    source.replace(source.find(placeholder),placeholder.size(),function);
    const char* raw=source.c_str();
    glslang::TShader shader(EShLangCompute);
    shader.setStrings(&raw,1);
    shader.setEnvInput(glslang::EShSourceGlsl,EShLangCompute,glslang::EShClientVulkan,100);
    shader.setEnvClient(glslang::EShClientVulkan,glslang::EShTargetVulkan_1_0);
    shader.setEnvTarget(glslang::EShTargetSpv,glslang::EShTargetSpv_1_0);
    auto flags=EShMessages(EShMsgSpvRules|EShMsgVulkanRules);
    if(!shader.parse(GetDefaultResources(),450,false,flags)) return {};
    glslang::TProgram program;
    program.addShader(&shader);
    if(!program.link(flags)) return {};
    std::vector<unsigned> binary;
    glslang::GlslangToSpv(*program.getIntermediate(EShLangCompute),binary);
    return binary;
}
}
