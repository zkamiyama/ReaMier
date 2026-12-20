# SPDX-License-Identifier: Unlicense
#Requires -Version 7.0
[CmdletBinding()]
param([string]$BuildDirectory = 'build', [Parameter(Mandatory=$true)][string]$DependencyRoot,
      [string]$Python = 'python')
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$BuildDirectory = [IO.Path]::GetFullPath($BuildDirectory)
$DependencyRoot = [IO.Path]::GetFullPath($DependencyRoot)
$Package = Join-Path $BuildDirectory 'package'
& cmake --install $BuildDirectory --config RelWithDebInfo --prefix $Package
if ($LASTEXITCODE -ne 0) { throw 'ReaMier install staging failed.' }
$Runtime = Join-Path $DependencyRoot 'mlt-runtime'
$Destination = Join-Path $Package 'UserPlugins/ReaMier/runtime'
New-Item -ItemType Directory -Force -Path $Destination | Out-Null
foreach ($Directory in @('bin', 'licenses')) {
    Copy-Item -LiteralPath (Join-Path $Runtime $Directory) -Destination $Destination -Recurse -Force
}
foreach ($Directory in @('lib/mlt', 'share/mlt')) {
    $Target = Join-Path $Destination $Directory
    New-Item -ItemType Directory -Force -Path $Target | Out-Null
    Copy-Item -Path (Join-Path $Runtime "$Directory/*") -Destination $Target -Recurse -Force
}
Copy-Item -LiteralPath (Join-Path $Runtime 'dependency-manifest.json') -Destination $Destination -Force

# Refuse a missing source bundle even if all binary build/tests passed. The
# collector's allowlist excludes unrelated NASM/MSYS/tool binary downloads.
$SourceTool = Join-Path $PSScriptRoot 'dependency_sources.py'
$SourceBundle = Join-Path $DependencyRoot 'dependency-sources'
& $Python $SourceTool verify --bundle $SourceBundle --runtime-manifest (Join-Path $Runtime 'dependency-manifest.json')
if ($LASTEXITCODE -ne 0) { throw 'Corresponding dependency sources are incomplete or do not match the runtime.' }
$Sources = Join-Path $Package 'DependencySources'
if (Test-Path -LiteralPath $Sources) { Remove-Item -LiteralPath $Sources -Recurse -Force }
Copy-Item -LiteralPath $SourceBundle -Destination $Sources -Recurse
$Instructions = @'
ReaMier dependency sources
=========================
The dependency-manifest.json in UserPlugins/ReaMier/runtime records exact revisions,
compiler information and FFmpeg configuration. Extract vcpkg-source.tar.gz and
mlt-source.tar.gz into separate source directories. downloads/ contains the source
archives for the MLT runtime and static color libraries. Each archive's
SHA512 matches the included pinned port recipe. source-manifest.json records the
SHA256, size, version, source URLs and recipe hashes; the runtime manifest binds it.
The vcpkg source contains the patches applied by these ports.

recipe/ contains the matching tools/build_mlt_windows.ps1, source collector and
cmake/mlt-runtime and cmake/color manifests and triplets. The script fetches the recorded commits, verifies pins and
uses MSVC with /MD. Place the included downloads in the vcpkg downloads directory
to reuse them. You can replace the dynamic libraries in UserPlugins/ReaMier/runtime
with ABI-compatible modified builds; ReaMier does not verify their signatures or
hashes before loading. All third-party notices remain applicable to those libraries.
'@
$Instructions | Set-Content -LiteralPath (Join-Path $Sources 'README.txt') -Encoding utf8
& $Python $SourceTool verify --bundle $Sources --runtime-manifest (Join-Path $Destination 'dependency-manifest.json')
if ($LASTEXITCODE -ne 0) { throw 'Packaged corresponding-source verification failed.' }
if (!$env:REAMIER_VK_PRIVATE -or !(Test-Path "$env:REAMIER_VK_PRIVATE/reamier_vk_loader.dll")) {
    throw 'Run tools/build_loader.ps1 and set REAMIER_VK_PRIVATE to its private directory'
}
$Vulkan=Join-Path $Destination 'vulkan'
New-Item -Type Directory -Force $Vulkan | Out-Null
Copy-Item "$env:REAMIER_VK_PRIVATE/*" $Vulkan -Recurse -Force
& "$PSScriptRoot/stage_lavapipe.ps1" -Root (Join-Path $Package 'UserPlugins')
Write-Host "Development package staged at $Package"
