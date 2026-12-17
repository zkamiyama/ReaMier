# SPDX-License-Identifier: GPL-3.0-or-later
# Invoked inside the vcpkg/MSVC build after glslang is installed.
param([string]$Root,[string]$Colors,[string]$PythonExe)
$ErrorActionPreference='Stop'
$Rev='3188549fba13bbdf3a5a98de2a38c2e71f04e21e'
$Src="$Root/placebo-source"
$Bin="$Root/placebo-build"
$Prefix="$Root/placebo-prefix"
if (!$env:VULKAN_SDK) {throw 'Vulkan SDK required'}
if (!(Test-Path "$Src/.git")) {Invoke-Checked git @('init',$Src)}
Invoke-Checked git @('-C',$Src,'fetch','--depth=1','https://github.com/haasn/libplacebo.git',$Rev)
Invoke-Checked git @('-C',$Src,'checkout','--detach',$Rev)
if ((git -C $Src rev-parse HEAD) -ne $Rev) {throw 'Unexpected libplacebo checkout'}
Invoke-Checked $PythonExe @('-m','pip','install','meson==1.7.2','jinja2==3.1.6','markupsafe==3.0.2')
$Old = @{}
foreach ($key in @('CC','CXX','INCLUDE','LIB','PATH')) {$Old[$key]=[Environment]::GetEnvironmentVariable($key)}
try {
    $env:CC='clang-cl'
    $env:CXX='clang-cl'
    # clang-cl relies on LIB for the Windows SDK and vcpkg import search.
    # Meson's Unix-style static library detection misses these .lib files.
    $Common="$Src/src/meson.build"
    $Code=(Get-Content -Raw $Common).Replace("cc.find_library('shlwapi', required: true)","declare_dependency(link_args: ['shlwapi.lib', 'dbghelp.lib'])")
    Set-Content $Common $Code -Encoding utf8
    $Glsl="$Src/src/glsl/meson.build"
    $Code=Get-Content -Raw $Glsl
    $Start=$Code.IndexOf('glslang = disabler()')
    $End=$Code.IndexOf("components.set('glslang'")
    if($Start -lt 0 -or $End -le $Start){throw 'Unexpected libplacebo glslang recipe'}
    $Libs=@(Get-ChildItem "$Colors/lib/*.lib" | Where-Object { $_.BaseName -match '^(glslang.*|SPIRV.*|GenericCodeGen|OSDependent|MachineIndependent|OGLCompiler)$' } | ForEach-Object {"'"+$_.FullName.Replace('\','/')+"'"})
    if($Libs.Count -lt 2){throw 'Missing glslang libraries'}
    $Code=$Code.Substring(0,$Start)+"glslang = declare_dependency(link_args: ["+($Libs -join ',')+"])`n"+$Code.Substring($End)
    Set-Content $Glsl $Code -Encoding utf8
    $env:INCLUDE="$Colors/include;$env:VULKAN_SDK/Include;$env:INCLUDE"
    $env:LIB="$Colors/lib;$env:VULKAN_SDK/Lib;$env:LIB"
    $env:PATH="$env:VULKAN_SDK/Bin;$env:PATH"
    $Vulkan="$Src/src/vulkan/meson.build"
    $Code=(Get-Content -Raw $Vulkan).Replace("dependency('vulkan', required: false)","declare_dependency(link_args: ['vulkan-1.lib'])")
    Set-Content $Vulkan $Code -Encoding utf8
    $Registry=(Get-ChildItem $env:VULKAN_SDK -Recurse -Filter vk.xml | Select-Object -First 1).FullName
    if(!$Registry){throw 'Missing Vulkan SDK vk.xml'}
    $Setup=@('-m','mesonbuild.mesonmain','setup',$Bin,$Src,"--prefix=$Prefix",'--libdir=lib','--buildtype=release',
        '-Db_vscrt=md','-Ddefault_library=shared','-Dprefer_static=false','-Dauto_features=disabled',
        '-Dvulkan=enabled','-Dvk-proc-addr=enabled',"-Dvulkan-registry=$Registry",'-Dglslang=enabled','-Ddemos=false')
    if(Test-Path "$Bin/meson-private/coredata.dat") {$Setup+='--wipe'}
    Invoke-Checked $PythonExe $Setup
    Invoke-Checked $PythonExe @('-m','mesonbuild.mesonmain','install','-C',$Bin)
} finally {
    foreach($key in $Old.Keys){[Environment]::SetEnvironmentVariable($key,$Old[$key])}
}
New-Item -Force -ItemType Directory "$Prefix/licenses" | Out-Null
Invoke-Checked git @('-C',$Src,'archive','--format=tar.gz',"-o","$Prefix/licenses/libplacebo-source.tar.gz",$Rev)
Copy-Item "$Src/LICENSE" "$Prefix/licenses/libplacebo-LGPL.txt" -Force
Copy-Item $PSCommandPath "$Prefix/licenses/" -Force
# Meson emits an MSVC import library. Expose its exact path to FindPkgConfig.
$Import=Get-ChildItem "$Prefix/lib" -Filter '*placebo*.lib' | Select-Object -First 1
if(!$Import){throw 'libplacebo import library missing'}
Copy-Item $Import.FullName "$Prefix/lib/reamier_placebo.lib" -Force
$Pc="$Prefix/lib/pkgconfig/libplacebo.pc"
$pcText=(Get-Content -Raw $Pc) -replace '(?m)^Libs:.*$',('Libs: -L'+$Prefix.Replace('\','/')+'/lib -lreamier_placebo')
Set-Content $Pc $pcText -Encoding ascii
# libplacebo/vulkan.h is also included by the MLT C translation units.
$env:INCLUDE="$env:VULKAN_SDK/Include;$env:INCLUDE"
$env:LIB="$env:VULKAN_SDK/Lib;$env:LIB"
