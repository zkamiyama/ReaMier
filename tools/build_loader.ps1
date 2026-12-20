# SPDX-License-Identifier: GPL-3.0-or-later
param([Parameter(Mandatory)][string]$Root)
$ErrorActionPreference='Stop'
$Root=[IO.Path]::GetFullPath($Root)
$prefix="$Root/sdk"
$dest="$Root/private"
New-Item -Type Directory -Force $dest | Out-Null
function Invoke-BuildCommand {
    param([string]$Program,[string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE) { throw "$Program failed: $LASTEXITCODE" }
}
$versions=[ordered]@{
    'Vulkan-Headers'='b5c8f996196ba4aa6d8f97e52b5d3b6e70f7e4e2'
    'Vulkan-Loader'='32fcb949e253cbeb40cda7ea76122b492db579ae'
}
foreach($project in $versions.Keys) {
    $src="$Root/$project"
    $rev=$versions[$project]
    Invoke-BuildCommand git @('init',$src)
    Invoke-BuildCommand git @('-C',$src,'fetch','--depth=1',"https://github.com/KhronosGroup/$project.git",$rev)
    Invoke-BuildCommand git @('-C',$src,'checkout','--detach',$rev)
    if ((git -C $src rev-parse HEAD) -ne $rev) {throw 'Unexpected Khronos revision'}
    Invoke-BuildCommand cmake @('-S',$src,'-B',"$src/build",'-G','Ninja','-DCMAKE_BUILD_TYPE=Release',"-DCMAKE_INSTALL_PREFIX=$prefix","-DCMAKE_PREFIX_PATH=$prefix",'-DBUILD_TESTS=OFF','-DVULKAN_HEADERS_ENABLE_TESTS=OFF','-DVULKAN_HEADERS_ENABLE_INSTALL=ON')
    Invoke-BuildCommand cmake @('--build',"$src/build",'--target','install','--parallel','4')
    Invoke-BuildCommand git @('-C',$src,'archive','--format=tar.gz',"-o","$dest/$project.tar.gz",$rev)
    Copy-Item "$src/LICENSE*" $dest -Force -Recurse
}
Copy-Item "$prefix/bin/vulkan-1.dll" "$dest/reamier_vk_loader.dll" -Force
$versions | ConvertTo-Json | Set-Content "$dest/revisions.json"
if($env:GITHUB_ENV) {
    "VULKAN_SDK=$prefix" >> $env:GITHUB_ENV
    "REAMIER_VK_PRIVATE=$dest" >> $env:GITHUB_ENV
}
