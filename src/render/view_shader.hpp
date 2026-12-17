// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "view_glsl.h"
#include <OpenColorIO/OpenColorIO.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
namespace reamier::detail {
// OCIO textures share one read-only float array. Keep the offsets stable
// for the lifetime of a compiled processor, including repeated LUTs.
namespace colorlib=OCIO_NAMESPACE;
inline void substitute(std::string& s,const std::string& key,const std::string& value){
    for(std::size_t i=0;(i=s.find(key,i))!=std::string::npos;i+=value.size())
        s.replace(i,key.size(),value);
}
template<class Desc,class Channel>
auto get_curve(Desc& d,unsigned i,const char*& t,const char*& s,unsigned& w,unsigned& h,
               Channel& ch,colorlib::Interpolation& mode,int)
    ->decltype(d.getTexture(i,t,s,w,h,ch,mode),void()){
    d.getTexture(i,t,s,w,h,ch,mode);
}
template<class Desc,class Channel>
void get_curve(Desc& d,unsigned i,const char*& t,const char*& s,unsigned& w,unsigned& h,
               Channel& ch,colorlib::Interpolation& mode,long){
    typename Desc::TextureDimensions dim;
    d.getTexture(i,t,s,w,h,ch,dim,mode);
}
inline bool bind_textures(colorlib::GpuShaderDesc& desc,std::string& code,std::vector<float>& values){
    const unsigned cubes=desc.getNum3DTextures(), curves=desc.getNumTextures();
    if(cubes>32 || curves>32) return false;
    for(unsigned i=0;i<cubes+curves;++i){
        const char *tex=nullptr,*sampler=nullptr;
        const float* data=nullptr;
        colorlib::Interpolation mode;
        unsigned w=0,h=1,z=1,channels=3;
        if(i<cubes){
            desc.get3DTexture(i,tex,sampler,w,mode);
            if(!lut_supported(0,1,w)) return false;
            z=h=w;
            desc.get3DTextureValues(i,data);
        }else{
            colorlib::GpuShaderCreator::TextureType ch;
            get_curve(desc,i-cubes,tex,sampler,w,h,ch,mode,0);
            channels=ch==colorlib::GpuShaderCreator::TEXTURE_RED_CHANNEL?1:3;
            desc.getTextureValues(i-cubes,data);
        }
        if(!sampler || !data || !w || !h || w>16777216 || h>16777216) return false;
        const auto n=std::uint64_t(w)*h*z*channels;
        if(!lut_fits(values.size(),n)) return false;
        const auto key="rmLut"+std::to_string(i);
        const std::string name=sampler;
        auto dim=i<cubes?"3D":code.find("sampler1D "+name+";")!=std::string::npos?"1D":"2D";
        const auto declaration=std::string("uniform sampler")+dim+" "+name+";";
        const auto pos=code.find(declaration);
        if(pos==std::string::npos) return false;
        code.erase(pos,declaration.size());
        for(const auto& call:{std::string("texture("),std::string("texture")+dim+"("}){
            substitute(code,call+name+",",key+"(");
            substitute(code,call+" "+name+",",key+"(");
        }
        if(code.find(key+"(")==std::string::npos) return false;
        std::string glsl=R"glsl(
vec4 KEYread(ivec3 p){
    ivec3 size=ivec3(WIDTH,HEIGHT,DEPTH);
    p=clamp(p,ivec3(0),size-1);
    int k=OFFSET+CHANNELS*(p.x+size.x*(p.y+size.y*p.z));
    if(CHANNELS==1) return vec4(uintBitsToFloat(other[k]),0.,0.,1.);
    return vec4(uintBitsToFloat(uvec3(other[k],other[k+1],other[k+2])),1.);
}
vec4 KEY(vec3 uv){
    vec3 p=clamp(uv,0.,1.)*vec3(WIDTH,HEIGHT,DEPTH)-0.5;
    if(NEAREST) return KEYread(ivec3(floor(p+0.5)));
    ivec3 lo=ivec3(floor(p));
    vec3 t=fract(p);
    vec4 result=vec4(0.);
    for(int z=0;z<2;z++) for(int y=0;y<2;y++) for(int x=0;x<2;x++){
        ivec3 d=ivec3(x,y,z);
        vec3 weight=mix(vec3(1.)-t,t,vec3(d));
        result+=KEYread(lo+d)*(weight.x*weight.y*weight.z);
    }
    return result;
}
vec4 KEY(vec2 uv){return KEY(vec3(uv,0.5));}
vec4 KEY(float uv){return KEY(vec3(uv,0.5,0.5));}
)glsl";
        substitute(glsl,"KEY",key);
        substitute(glsl,"WIDTH",std::to_string(w));
        substitute(glsl,"HEIGHT",std::to_string(h));
        substitute(glsl,"DEPTH",std::to_string(z));
        substitute(glsl,"OFFSET",std::to_string(values.size()));
        substitute(glsl,"CHANNELS",std::to_string(channels));
        substitute(glsl,"NEAREST",mode==colorlib::INTERP_TETRAHEDRAL || mode==colorlib::INTERP_NEAREST?"true":"false");
        code=glsl+code;
        values.insert(values.end(),data,data+n);
    }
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
