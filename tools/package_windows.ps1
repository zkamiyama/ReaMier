# SPDX-License-Identifier: Unlicense
[CmdletBinding()]
param([string]$BuildDirectory = 'build', [Parameter(Mandatory=$true)][string]$DependencyRoot)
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

# Ship the exact upstream source archives together with the pinned vcpkg ports
# and MLT source. The ports retain every applied patch and the build recipe.
$Sources = Join-Path $Package 'DependencySources'
$Archives = Join-Path $Sources 'downloads'
New-Item -ItemType Directory -Force -Path $Archives | Out-Null
Get-ChildItem -LiteralPath (Join-Path $DependencyRoot 'vcpkg/downloads') -File |
    Where-Object { $_.Name -match '\.(tar\.(gz|bz2|xz|zst)|tgz|zip|7z)$' } |
    Copy-Item -Destination $Archives -Force
foreach ($Repository in @('vcpkg', 'mlt')) {
    $Source = Join-Path $DependencyRoot $Repository
    & git -C $Source archive --format=tar.gz "--output=$(Join-Path $Sources "$Repository-source.tar.gz")" HEAD
    if ($LASTEXITCODE -ne 0) { throw "Cannot archive corresponding $Repository source." }
}
$Instructions = @'
ReaMier dependency sources
=========================
The dependency-manifest.json in UserPlugins/ReaMier/runtime records exact revisions,
compiler information and FFmpeg configuration. Extract vcpkg-source.tar.gz and
mlt-source.tar.gz into separate source directories. downloads/ contains the source
archives consumed by the pinned ports. The vcpkg ports include their applied patches.

Rebuild with the matching ReaMier source tools/build_mlt_windows.ps1 and
cmake/mlt-runtime. The script also fetches the recorded commits, verifies pins and
uses MSVC with /MD. Place the included downloads in the vcpkg downloads directory
to reuse them. You can replace the dynamic libraries in UserPlugins/ReaMier/runtime
with ABI-compatible modified builds; ReaMier does not verify their signatures or
hashes before loading. All third-party notices remain applicable to those libraries.
'@
$Instructions | Set-Content -LiteralPath (Join-Path $Sources 'README.txt') -Encoding utf8
Write-Host "Development package staged at $Package"
