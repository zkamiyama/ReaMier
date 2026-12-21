#Requires -Version 7.0
# SPDX-License-Identifier: GPL-3.0-or-later
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$OutputDirectory
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$Package = (Resolve-Path -LiteralPath $Package).Path
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
$Project = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../CMakeLists.txt')
if ($Project -notmatch '(?m)^project\(ReaMier VERSION ([0-9]+\.[0-9]+\.[0-9]+) LANGUAGES ') {
    throw 'Could not read the version from CMakeLists.txt.'
}
$Version = $Matches[1]
foreach ($File in @(
    'UserPlugins/reaper_reamier.dll', 'UserPlugins/FX/ReaMier.clap',
    'UserPlugins/ReaMier/normalize_media.py', 'Effects/ReaMier/video_control_v1.jsfx',
    'DISTRIBUTION-SOURCES.md', 'UserPlugins/ReaMier/runtime/dependency-manifest.json',
    'LICENSE', 'THIRD_PARTY_NOTICES.md'
)) {
    $Item = Join-Path $Package $File
    if (!(Test-Path -LiteralPath $Item -PathType Leaf) -or (Get-Item -LiteralPath $Item).Length -eq 0) {
        throw "The tested Windows package is missing $File."
    }
}
if ((Test-Path -LiteralPath (Join-Path $Package 'DependencySources')) -or
    (Get-ChildItem -LiteralPath $Package -File -Recurse | Where-Object {
        $_.Name -match '\.(tar(?:\.(gz|xz|bz2|zst))?|tgz|txz|tbz2|zip|7z)$'
    } | Select-Object -First 1)) {
    throw 'Separate corresponding source archives before building the runtime-only installer.'
}
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$Asset = Join-Path $OutputDirectory 'ReaMier-windows-x64-setup.exe'
if (Test-Path -LiteralPath $Asset) { throw "Refusing to reuse a previous installer: $Asset" }

# https://github.com/jrsoftware/issrc/releases/expanded_assets/is-6_7_4
$CompilerUrl = 'https://github.com/jrsoftware/issrc/releases/download/is-6_7_4/innosetup-6.7.4.exe'
$CompilerSha256 = 'a549929319f9120716677c685535ca4671e4b937b5fdc87e2585f32d8eb30e8c'
$Temp = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ("reamier-inno-" + [guid]::NewGuid()))
try {
    $Acquired = Join-Path $Temp.FullName 'compiler-setup.exe'
    $Compiler = Join-Path $Temp.FullName 'Inno Setup'
    Invoke-WebRequest -Uri $CompilerUrl -OutFile $Acquired -TimeoutSec 120
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Acquired).Hash -ne $CompilerSha256) {
        throw 'The Inno Setup compiler installer does not match its pinned SHA-256.'
    }
    $Proc = Start-Process -FilePath $Acquired -ArgumentList @(
        '/SP-', '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART',
        '/CURRENTUSER', ('/DIR="{0}"' -f $Compiler)
    ) -Wait -PassThru
    if ($Proc.ExitCode -ne 0) { throw "Inno Setup provisioning failed ($($Proc.ExitCode))." }
    $Iscc = Join-Path $Compiler 'ISCC.exe'
    $License = Join-Path $Compiler 'license.txt'
    if (!(Test-Path -LiteralPath $Iscc -PathType Leaf) -or !(Test-Path -LiteralPath $License -PathType Leaf)) {
        throw 'The pinned Inno Setup compiler or its license was not installed into the requested directory.'
    }
    $Defines = @(
        "/DPackageDir=$Package", "/DSetupOutput=$OutputDirectory",
        "/DReleaseVersion=$Version", "/DInnoLicense=$License"
    )
    & $Iscc @Defines (Join-Path $PSScriptRoot 'reamier_installer.iss') 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $Asset -PathType Leaf)) {
        throw 'Building the Windows resource installer failed.'
    }
    Get-FileHash -Algorithm SHA256 -LiteralPath $Asset | Format-List
} finally {
    Remove-Item -LiteralPath $Temp.FullName -Recurse -Force
}
