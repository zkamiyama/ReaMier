# SPDX-License-Identifier: GPL-3.0-or-later
param([Parameter(Mandatory)][string]$Root)
$ErrorActionPreference='Stop'
$dest=Join-Path $Root 'ReaMier/runtime/lavapipe'
New-Item -ItemType Directory -Force $dest | Out-Null
$tmp=New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))
try {
    $url='https://github.com/pal1000/mesa-dist-win/releases/download/26.3.2/mesa3d-26.3.2-release-msvc.7z'
    $hash='c84f03ab5732298821e9d72c9d459f5301a1f1a98ce9a195f0e5fabfc8056d08'
    curl.exe --retry 3 -fsSL $url -o "$tmp/mesa.7z"
    if ($LASTEXITCODE -or (Get-FileHash "$tmp/mesa.7z").Hash -ne $hash) { throw 'Invalid Mesa archive' }
    7z e "$tmp/mesa.7z" x64/vulkan_lvp.dll "-o$tmp" -y
    if ($LASTEXITCODE) { throw 'Missing x64 Lavapipe' }
    Copy-Item "$tmp/vulkan_lvp.dll" "$dest/reamier_lvp.dll" -Force
    "$url SHA256 $hash" | Set-Content "$dest/ORIGIN.txt"
    curl.exe --retry 3 -fsSL https://archive.mesa3d.org/mesa-26.3.2.tar.xz -o "$tmp/mesa.tar.xz"
    if ($LASTEXITCODE) { throw 'Missing Mesa sources' }
    Copy-Item "$tmp/mesa.tar.xz" "$dest/mesa-26.3.2.tar.xz" -Force
    tar -xf "$tmp/mesa.tar.xz" -C "$dest" --strip-components=2 mesa-26.3.2/docs/license.rst
    if ($LASTEXITCODE) { throw 'Missing Mesa notice' }
    curl.exe --retry 3 -fsSL https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-21.1.8/llvm/LICENSE.TXT -o "$dest/LLVM-LICENSE.txt"
    if ($LASTEXITCODE) { throw 'Missing LLVM notice' }
} finally { Remove-Item -LiteralPath $tmp.FullName -Force -Recurse }
