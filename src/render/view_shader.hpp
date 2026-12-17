// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "view_glsl.h"
#include <OpenColorIO/OpenColorIO.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
namespace reamier::detail {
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
