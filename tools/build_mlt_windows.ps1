# SPDX-License-Identifier: Unlicense
#Requires -Version 7.0
# Build the pinned MSVC x64 MLT/FFmpeg development and runtime prefix.
# Run from an x64 VS 2022 developer environment with CMake, Ninja, Git and pwsh.
# The source-level recipe is verified; a successful native Windows CI run is the
# acceptance gate. It does not use MinGW DLLs or depend on a system FFmpeg install.
[CmdletBinding()]
param(
    [string]$BuildRoot = (Join-Path $PSScriptRoot '../.deps/windows'),
    [string]$InstallRoot = '',
    [string]$Python = 'python',
    [string]$PlaceboPrefix = '',
    [ValidateRange(1, 64)][int]$Jobs = 4
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (-not $IsWindows) { throw 'This dependency build requires native Windows x64.' }

$MltRevision = '18ad2bc940a82cc5dc33897dd0d656eef7c6b48c' # MLT 7.43.0
$VcpkgRevision = '3a05e733cb7f1740214b9e3476b6bf5b7a6aaae6'
$Triplet = 'reamier-x64-windows'
$Configuration = 'RelWithDebInfo'
$ProjectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
if ($BuildRoot -match '\s') { throw 'FFmpeg vcpkg builds require a build path without whitespace.' }
if (-not $InstallRoot) { $InstallRoot = Join-Path $BuildRoot 'mlt-runtime' }
$InstallRoot = [IO.Path]::GetFullPath($InstallRoot)
if ($InstallRoot -match '[\r\n]') { throw 'Install path cannot contain a newline.' }
foreach ($Tool in @('git', 'cmake', 'ninja', 'cl.exe', $Python)) { $null = Get-Command $Tool -ErrorAction Stop }
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    throw 'Activate the VS 2022 x64 developer environment before running this script.'
}

function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with code $LASTEXITCODE" }
}

function Read-Command {
    param([string]$Program, [string[]]$Arguments)
    $Lines = & $Program @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with code ${LASTEXITCODE}: $Lines" }
    return ($Lines | ForEach-Object { "$_" }) -join "`n"
}

function Get-PinnedSource {
    param([string]$Directory, [string]$Repository, [string]$Revision)
    if (-not (Test-Path (Join-Path $Directory '.git'))) {
        New-Item -ItemType Directory -Force -Path $Directory | Out-Null
        Invoke-Checked 'git' @('init', $Directory)
        Invoke-Checked 'git' @('-C', $Directory, 'remote', 'add', 'origin', $Repository)
    }
    $Remote = Read-Command 'git' @('-C', $Directory, 'remote', 'get-url', 'origin')
    if ($Remote.Trim() -ne $Repository) { throw "Unexpected source remote in $Directory" }
    $Dirty = Read-Command 'git' @('-C', $Directory, 'status', '--porcelain', '--untracked-files=no')
    if ($Dirty.Trim()) { throw "Refusing to overwrite modified dependency sources in $Directory" }
    Invoke-Checked 'git' @('-C', $Directory, 'fetch', '--depth', '1', 'origin', $Revision)
    Invoke-Checked 'git' @('-C', $Directory, 'checkout', '--detach', $Revision)
    $Actual = Read-Command 'git' @('-C', $Directory, 'rev-parse', 'HEAD')
    if ($Actual.Trim() -ne $Revision) { throw "Source revision mismatch in $Directory" }
}

New-Item -ItemType Directory -Force -Path $BuildRoot, $InstallRoot | Out-Null
$VcpkgSource = Join-Path $BuildRoot 'vcpkg'
$MltSource = Join-Path $BuildRoot 'mlt'
$Installed = Join-Path $BuildRoot 'vcpkg_installed'
$MltBuild = Join-Path $BuildRoot 'mlt-build'
$ManifestRoot = Join-Path $ProjectRoot 'cmake/mlt-runtime'
$OverlayTriplets = Join-Path $ManifestRoot 'triplets'
$Manifest = Get-Content -Raw (Join-Path $ManifestRoot 'vcpkg.json') | ConvertFrom-Json
if ($Manifest.'builtin-baseline' -ne $VcpkgRevision) { throw 'The script and vcpkg manifest pins disagree.' }
Get-PinnedSource $VcpkgSource 'https://github.com/microsoft/vcpkg.git' $VcpkgRevision
Get-PinnedSource $MltSource 'https://github.com/zkamiyama/mlt.git' $MltRevision
$env:VCPKG_ROOT = $VcpkgSource

Invoke-Checked (Join-Path $VcpkgSource 'bootstrap-vcpkg.bat') @('-disableMetrics')
$Vcpkg = Join-Path $VcpkgSource 'vcpkg.exe'
$BinaryCache = Join-Path $BuildRoot 'binary-cache'
New-Item -ItemType Directory -Force -Path $BinaryCache | Out-Null
if (-not $env:VCPKG_BINARY_SOURCES) { $env:VCPKG_BINARY_SOURCES = "clear;files,$BinaryCache,readwrite" }
Invoke-Checked $Vcpkg @(
    'install', "--x-manifest-root=$ManifestRoot", "--x-install-root=$Installed",
    "--triplet=$Triplet", '--host-triplet=x64-windows', "--overlay-triplets=$OverlayTriplets",
    # --clean-after-build also deletes downloaded source archives. Keep them
    # available for the source bundle and future builds, but discard build trees.
    '--clean-buildtrees-after-build', '--clean-packages-after-build'
)
$DependencyPrefix = Join-Path $Installed $Triplet
# Static color and EXR dependencies avoid binding unrelated DLLs in the REAPER process.
$ColorRoot = Join-Path $BuildRoot 'color-installed'
$ColorManifest = Join-Path $ProjectRoot 'cmake/color'
$ColorTriplet = 'reamier-static'
Invoke-Checked $Vcpkg @(
    'install', "--x-manifest-root=$ColorManifest", "--x-install-root=$ColorRoot",
    "--triplet=$ColorTriplet", '--host-triplet=x64-windows', "--overlay-triplets=$OverlayTriplets",
    '--clean-buildtrees-after-build', '--clean-packages-after-build'
)
$ColorPrefix = Join-Path $ColorRoot $ColorTriplet
if ($env:GITHUB_ENV) {
    Add-Content -LiteralPath $env:GITHUB_ENV -Value "REAMIER_COLOR_PREFIX=$ColorPrefix" -Encoding utf8
}
$Pkgconf = Join-Path $Installed 'x64-windows/tools/pkgconf/pkgconf.exe'
if (-not (Test-Path $Pkgconf)) { throw 'The pinned host pkgconf executable was not installed.' }

# Use a clean copy. The sole GLib call in this revision duplicates a
# bounded bundle name and is paired with free(). Use the MSVC CRT instead.
$Patched = Join-Path $BuildRoot 'mlt-msvc'
New-Item -ItemType Directory -Force -Path $Patched | Out-Null
Invoke-Checked 'git' @('-C',$MltSource,'archive','--format=tar',"--output=$BuildRoot/mlt.tar",'HEAD')
Invoke-Checked 'tar' @('-xf',"$BuildRoot/mlt.tar",'-C',$Patched)
$Factory = Join-Path $Patched 'src/modules/openfx/factory.c'
$Shim = @'
#include <string.h>
static char *bundle_name(const char *src, size_t n) {
    char *copy = malloc(n + 1);
    if (copy) { memcpy(copy, src, n); copy[n] = 0; }
    return copy;
}
'@
$Code = (Get-Content -Raw $Factory).Replace('#include <glib.h>', $Shim).Replace('g_strndup(', 'bundle_name(')
# The extension must not override the host process color configuration.
$Code = $Code.Replace('setenv("OCIO", "ocio://ocio://default", 1);', '/* preserve host OCIO */')
$Code = $Code.Replace('MLT_REPOSITORY', '__declspec(dllexport) MLT_REPOSITORY')
Set-Content $Factory $Code -Encoding utf8
$Module = Join-Path $Patched 'src/modules/openfx/CMakeLists.txt'
$Code = (Get-Content -Raw $Module).Replace('GPL AND TARGET PkgConfig::glib','GPL').Replace('PkgConfig::glib','shell32')
Set-Content $Module $Code -Encoding utf8
# MSVC exposes the mode bits, but not the POSIX predicate macros.
$PlaceboFactory = Join-Path $Patched 'src/modules/placebo/factory.c'
$Stat = @'
#include <sys/stat.h>
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
'@
$Code = (Get-Content -Raw $PlaceboFactory).Replace('#include <sys/stat.h>', $Stat)
Set-Content $PlaceboFactory $Code -Encoding utf8
# libplacebo accepts an explicit GPA. Resolve the same private loader as
# ReaMier relative to runtime/lib/mlt/mltplacebo.dll, never through PATH.
$Context=Join-Path $Patched 'src/modules/placebo/gpu_context.c'
$Code=Get-Content -Raw $Context
$OldLoader='s_vulkan_dll = LoadLibraryA("vulkan-1.dll");'
if (!$Code.Contains($OldLoader)) {throw 'MLT loader patch needs review'}
$PrivateLoader=@'
    if (!s_vulkan_dll) {
        HMODULE owner = NULL;
        wchar_t path[32768];
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&s_vulkan_dll, &owner))
            return 0;
        DWORD n = GetModuleFileNameW(owner, path, 32768);
        if (!n || n >= 32768) return 0;
        for (unsigned i = 0; i < 3; ++i) {
            wchar_t *slash = wcsrchr(path, L'\\');
            if (!slash) return 0;
            *slash = 0;
        }
        if (wcscat_s(path, 32768, L"\\vulkan\\reamier_vk_loader.dll")) return 0;
        s_vulkan_dll = LoadLibraryExW(path, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
'@
$Code=$Code.Replace($OldLoader,$PrivateLoader).Replace('vulkan-1.dll','reamier_vk_loader.dll')
Set-Content $Context $Code -Encoding utf8
$Options = @(
    '-S', $Patched, '-B', $MltBuild, '-G', 'Ninja',
    "-DCMAKE_TOOLCHAIN_FILE=$VcpkgSource/scripts/buildsystems/vcpkg.cmake",
    '-DVCPKG_MANIFEST_MODE=OFF', "-DVCPKG_INSTALLED_DIR=$Installed",
    "-DVCPKG_TARGET_TRIPLET=$Triplet", "-DVCPKG_OVERLAY_TRIPLETS=$OverlayTriplets",
    "-DCMAKE_BUILD_TYPE=$Configuration", "-DCMAKE_INSTALL_PREFIX=$InstallRoot",
    '-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl', '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL',
    # MLT's public Windows headers need pthread.h even in the melt diagnostic
    # target, whose private MLT dependency does not propagate that include path.
    # Upstream melt.c includes SDL.h on Windows unless its MELT_NOSDL guard is
    # enabled. The diagnostic only queries services, so it needs no SDL runtime.
    "-DCMAKE_C_FLAGS=/I$DependencyPrefix/include /DMELT_NOSDL", "-DCMAKE_CXX_FLAGS=/I$DependencyPrefix/include",
    "-DPKG_CONFIG_EXECUTABLE=$Pkgconf", '-DWINDOWS_DEPLOY=OFF',
    '-DGPL=ON', '-DMOD_OPENFX=ON', '-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE', '-DGPL3=OFF', '-DBUILD_TESTING=OFF', '-DBUILD_DOCS=OFF', '-DCLANG_FORMAT=OFF',
    '-DMOD_AVFORMAT=ON', '-DUSE_AVDEVICE=OFF', '-DUSE_LADSPA=OFF', '-DUSE_LV2=OFF', '-DUSE_VST2=OFF'
)
foreach ($Module in @(
    'DECKLINK', 'FREI0R', 'GDK', 'GLAXNIMATE_QT6', 'JACKRACK', 'KDENLIVE', 'MOVIT', 'NDI',
    'NORMALIZE', 'OLDFILM', 'OPENCV', 'PLUS', 'PLUSGPL', 'QT6', 'RESAMPLE',
    'RTAUDIO', 'RUBBERBAND', 'RNNOISE', 'SDL1', 'SDL2', 'SOX', 'SPATIALAUDIO', 'VIDSTAB', 'VORBIS', 'XINE', 'XML'
)) { $Options += "-DMOD_$Module=OFF" }
foreach ($Binding in @('CSHARP', 'JAVA', 'LUA', 'NODEJS', 'PERL', 'PHP', 'PYTHON', 'RUBY', 'TCL')) {
    $Options += "-DSWIG_$Binding=OFF"
}
if (!$PlaceboPrefix) {
    & "$PSScriptRoot/build_placebo.ps1" -Root $BuildRoot -Colors $ColorPrefix -PythonExe $Python
    $PlaceboPrefix=Join-Path $BuildRoot 'placebo-prefix'
}
if ($PlaceboPrefix) {
    $PlaceboPrefix = (Resolve-Path -LiteralPath $PlaceboPrefix).Path
    if (-not (Test-Path "$PlaceboPrefix/lib/pkgconfig/libplacebo.pc")) { throw "Missing libplacebo.pc" }
    $env:PKG_CONFIG_PATH = "$PlaceboPrefix/lib/pkgconfig;$env:PKG_CONFIG_PATH"
    $Options += '-DMOD_PLACEBO=ON'
} else { $Options += '-DMOD_PLACEBO=OFF' }
Invoke-Checked 'cmake' $Options
Invoke-Checked 'cmake' @('--build', $MltBuild, '--config', $Configuration, '--parallel', "$Jobs")
Invoke-Checked 'cmake' @('--install', $MltBuild, '--config', $Configuration)

$RuntimeBin = Join-Path $InstallRoot 'bin'
New-Item -ItemType Directory -Force -Path $RuntimeBin | Out-Null
Get-ChildItem -LiteralPath (Join-Path $DependencyPrefix 'bin') -Filter '*.dll' -File |
    Copy-Item -Destination $RuntimeBin -Force
foreach ($Tool in @('ffmpeg.exe', 'ffprobe.exe')) {
    Copy-Item -LiteralPath (Join-Path $DependencyPrefix "tools/ffmpeg/$Tool") -Destination $RuntimeBin -Force
}
# MLT public Windows headers include pthread.h. Keep these dependency headers
# in this SDK prefix; the application target adds both include roots.
Copy-Item -Path (Join-Path $DependencyPrefix 'include/*') -Destination (Join-Path $InstallRoot 'include') -Recurse -Force

$Licenses = Join-Path $InstallRoot 'licenses'
$ColorLicenses = Join-Path $Licenses "static-color"
New-Item -ItemType Directory -Force -Path $ColorLicenses | Out-Null
foreach ($Port in (Get-ChildItem -LiteralPath (Join-Path $ColorPrefix "share") -Directory)) {
    $Notice = Join-Path $Port.FullName "copyright"
    if (Test-Path $Notice) { Copy-Item $Notice (Join-Path $ColorLicenses "$($Port.Name).txt") -Force }
}
New-Item -ItemType Directory -Force -Path $Licenses | Out-Null
Copy-Item -LiteralPath (Join-Path $MltSource 'COPYING') -Destination (Join-Path $Licenses 'mlt-LGPL.txt') -Force
Copy-Item (Join-Path $MltSource 'GPL') (Join-Path $Licenses 'mlt-openfx-GPL.txt') -Force
foreach ($Port in (Get-ChildItem -LiteralPath (Join-Path $DependencyPrefix 'share') -Directory)) {
    $Copyright = Join-Path $Port.FullName 'copyright'
    if (Test-Path $Copyright) { Copy-Item -LiteralPath $Copyright -Destination (Join-Path $Licenses "$($Port.Name).txt") -Force }
}

if ($PlaceboPrefix) {
    Copy-Item "$PlaceboPrefix/bin/*.dll" $RuntimeBin -Force
    Copy-Item "$PlaceboPrefix/licenses/*" $Licenses -Recurse -Force
}
$env:PATH = "$RuntimeBin;$env:PATH"
$env:MLT_REPOSITORY = Join-Path $InstallRoot 'lib/mlt'
$env:MLT_DATA = Join-Path $InstallRoot 'share/mlt'
$env:MLT_ROOT = $InstallRoot
$env:MLT_DEPENDENCY_INCLUDE_DIR = Join-Path $InstallRoot 'include'
foreach ($Required in @('bin/mlt-7.dll', 'lib/mlt-7.lib', 'include/mlt-7/framework/mlt_export.h', 'lib/mlt/mltavformat.dll', 'lib/mlt/mltplacebo.dll', 'lib/mlt/mltopenfx.dll')) {
    if (-not (Test-Path (Join-Path $InstallRoot $Required))) { throw "Expected MSVC MLT artifact is missing: $Required" }
}
$Ffmpeg = Join-Path $RuntimeBin 'ffmpeg.exe'
$BuildConf = Read-Command $Ffmpeg @('-hide_banner', '-buildconf')
if ($BuildConf -match '--enable-(gpl|nonfree|version3)\b') { throw 'Unexpected FFmpeg license-altering feature in the minimal build.' }
$Encoders = Read-Command $Ffmpeg @('-hide_banner', '-encoders')
if ($Encoders -notmatch '\bffv1\b' -or $Encoders -notmatch '\bpng\b') { throw 'Required FFV1/PNG fixture encoders are absent.' }
if ($PlaceboPrefix) {
    $Filters = Read-Command (Join-Path $RuntimeBin 'melt.exe') @('-repository', $env:MLT_REPOSITORY, '-query', 'filters')
    if ($Filters -notmatch 'placebo[.]render') { throw 'MLT placebo.render unavailable' }
}
$Producers = Read-Command (Join-Path $RuntimeBin 'melt.exe') @('-repository', $env:MLT_REPOSITORY, '-query', 'producers')
if ($Producers -notmatch '\bavformat\b') { throw 'The installed MLT avformat module could not load.' }
# melt itself is GPL even when MLT's optional GPL modules are disabled. Keep the
# build diagnostic outside the application runtime prefix and preserve its license.
$Diagnostics = Join-Path $BuildRoot 'diagnostics'
New-Item -ItemType Directory -Force -Path $Diagnostics | Out-Null
Move-Item -LiteralPath (Join-Path $RuntimeBin 'melt.exe') -Destination (Join-Path $Diagnostics 'melt.exe') -Force
Copy-Item -LiteralPath (Join-Path $MltSource 'GPL') -Destination (Join-Path $Diagnostics 'melt-GPL.txt') -Force

$Files = Get-ChildItem -LiteralPath $RuntimeBin -File |
    Where-Object { $_.Extension -in @('.dll', '.exe') } |
    ForEach-Object { @{ name = $_.Name; sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant() } }
$BuildRecord = [ordered]@{
    schema_version = 1
    architecture = 'x64'
    compiler = 'MSVC v143'
    compiler_file_version = (Get-Item (Get-Command 'cl.exe').Source).VersionInfo.FileVersion
    mlt_revision = $MltRevision
    mlt_version = '7.43.0'
    mlt_modules = @('core', 'avformat', 'openfx')
    mlt_gpl = $true
    vcpkg_revision = $VcpkgRevision
    vcpkg_tool_version = Read-Command $Vcpkg @('--version')
    triplet = $Triplet
    crt = 'dynamic /MD'
    ffmpeg_version = Read-Command $Ffmpeg @('-version')
    ffmpeg_build_configuration = $BuildConf
    cmake_version = Read-Command 'cmake' @('--version')
    ninja_version = Read-Command 'ninja' @('--version')
    mlt_configure_argv = $Options
    runtime_files = @($Files)
    upstream_mlt = "https://github.com/zkamiyama/mlt/tree/$MltRevision"
    upstream_vcpkg = "https://github.com/microsoft/vcpkg/tree/$VcpkgRevision"
}
$RuntimeManifest = Join-Path $InstallRoot 'dependency-manifest.json'
$BuildRecord | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $RuntimeManifest -Encoding utf8
# A binary cache hit need not download any source. Independently collect exactly
# the runtime and static color ports using their pinned recipes and upstream SHA512 values.
$SourceBundle = Join-Path $BuildRoot 'dependency-sources'
$SourceTool = Join-Path $ProjectRoot 'tools/dependency_sources.py'
Invoke-Checked $Python @(
    $SourceTool, 'collect', '--vcpkg-root', $VcpkgSource, '--mlt-root', $MltSource,
    '--bundle', $SourceBundle, '--runtime-manifest', $RuntimeManifest,
    '--vcpkg-command', $Vcpkg, '--download-cache', (Join-Path $VcpkgSource 'downloads')
)
$BuildRecord['source_manifest_sha256'] = (Get-FileHash -LiteralPath (Join-Path $SourceBundle 'source-manifest.json') -Algorithm SHA256).Hash.ToLowerInvariant()
$BuildRecord | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $RuntimeManifest -Encoding utf8
Invoke-Checked $Python @($SourceTool, 'verify', '--bundle', $SourceBundle, '--runtime-manifest', $RuntimeManifest)
if ($env:GITHUB_ENV) {
    Add-Content -LiteralPath $env:GITHUB_ENV -Value "REAMIER_OFX_HEADERS=$Patched/src/modules/openfx/openfx/include" -Encoding utf8
    foreach ($Name in @('MLT_ROOT', 'MLT_REPOSITORY', 'MLT_DATA', 'MLT_DEPENDENCY_INCLUDE_DIR')) {
        $Value = [Environment]::GetEnvironmentVariable($Name)
        Add-Content -LiteralPath $env:GITHUB_ENV -Value "$Name=$Value" -Encoding utf8
    }
    Add-Content -LiteralPath $env:GITHUB_PATH -Value $RuntimeBin -Encoding utf8
}
Write-Host "MSVC MLT runtime is ready at $InstallRoot"

