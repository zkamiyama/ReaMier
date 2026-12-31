#Requires -Version 7.0
# SPDX-License-Identifier: GPL-3.0-or-later
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$Installer
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$Package = (Resolve-Path -LiteralPath $Package).Path
$Installer = (Resolve-Path -LiteralPath $Installer).Path
$Standard = Join-Path ([Environment]::GetFolderPath([Environment+SpecialFolder]::ApplicationData)) 'REAPER'
# We exercise the true default selection only in a fresh hosted account.
if (Test-Path -LiteralPath $Standard) {
    throw "Refusing to write into a pre-existing default REAPER resource path: $Standard"
}
$Temp = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ("reamier-installer-smoke-" + [guid]::NewGuid()))
$OwnedStandard = $false
$FakeReaper = $null
$Pass = 0

Add-Type -TypeDefinition @'
using System.Runtime.InteropServices;
public static class InstalledRam {
    [DllImport("kernel32.dll")]
    public static extern bool GetPhysicallyInstalledSystemMemory(out ulong kib);
}
'@
function Test-CacheDefault([string]$Root) {
    [UInt64]$KiB = 0
    $Snapshot = Join-Path $Root 'ReaMier/viewer-cache-mib.txt'
    if ([InstalledRam]::GetPhysicallyInstalledSystemMemory([ref]$KiB) -and $KiB -ge 2048) {
        $Expected = [Math]::Floor($KiB / 2048)
        if ((Get-Content -LiteralPath $Snapshot -Raw).Trim() -cne "$Expected") {
            throw 'Viewer cap must be half the installed RAM in MiB.'
        }
    } elseif (Test-Path -LiteralPath $Snapshot) {
        throw 'Setup stored an unknown RAM size.'
    }
}
function Invoke-Setup([string]$Destination = '', [switch]$WarmFx, [switch]$NoToolbar, [switch]$VideoDocks) {
    $script:Pass++
    $Log = Join-Path $Temp.FullName ("setup-{0}.log" -f $script:Pass)
    $SetupArgs = @('/SP-', '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/LOG="{0}"' -f $Log))
    if ($Destination) { $SetupArgs += ('/DIR="{0}"' -f $Destination) }
    if ($WarmFx) { $SetupArgs += '/TASKS=warmfx,toolbar' }
    if ($VideoDocks) { $SetupArgs += '/TASKS=videodocks' }
    elseif ($NoToolbar) { $SetupArgs += '/MERGETASKS=!toolbar' }
    # A relative cache path deliberately disables persistence. The helper
    # must enter the plug-in and report that no cache was saved without
    # failing the installation or launching software compilation in CI.
    $Previous = $env:REAMIER_KERNEL_CACHE
    try {
        $env:REAMIER_KERNEL_CACHE = 'relative-cache-disabled'
        $Process = Start-Process -FilePath $Installer -ArgumentList $SetupArgs -Wait -PassThru
    } finally {
        $env:REAMIER_KERNEL_CACHE = $Previous
    }
    if ($Process.ExitCode -eq 0) {
        $Records = @(Select-String -LiteralPath $Log -SimpleMatch 'ReaMier effect warmup result')
        if ($WarmFx) {
            if ($Records.Count -ne 1 -or $Records[0].Line -notmatch 'ReaMier effect warmup result: 1$') {
                throw 'Expected one optional warmup attempt with cache disabled.'
            }
        } elseif ($Records.Count -ne 0) {
            throw 'Setup ran the optional warmup without consent.'
        }
    }
    if (Test-Path -LiteralPath $Log) { Get-Content -LiteralPath $Log -Tail 6 | Write-Host }
    return $Process.ExitCode
}
function Initialize-Fixture([string]$Root) {
    New-Item -ItemType Directory -Path $Root | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $Root 'UserPlugins') | Out-Null
    Set-Content -LiteralPath (Join-Path $Root 'reaper.ini') -Value '[reaper]', 'example_fixture=unchanged'
    Set-Content -LiteralPath (Join-Path $Root 'UserPlugins/other-plugin-preserve.txt') -Value 'Unrelated plug-in'
}
function Test-Payload([string]$Root, [switch]$Upgrade) {
    $Distribution = Join-Path $Root 'ReaMier/Distribution'
    $Sources = Join-Path $Distribution 'DependencySources'
    if (!$Upgrade -and (Test-Path -LiteralPath $Sources)) {
        throw 'The lightweight installer extracted the dependency source bundle.'
    }
    if (Test-Path -LiteralPath (Join-Path $Root 'DependencySources')) {
        throw 'The installer wrote sources into the REAPER resource root.'
    }
    $Notes = Get-Content -LiteralPath (Join-Path $Distribution 'docs/release-notes.md') -Raw -Encoding utf8
    if ($Notes -notmatch '^# ReaMier (v[0-9]+\.[0-9]+\.[0-9]+)\s') { throw 'Missing installed release version.' }
    $Base = "https://github.com/zkamiyama/ReaMier/releases/download/$($Matches[1])/"
    foreach ($Link in @("${Base}ReaMier-source.tar.gz", "${Base}ReaMier-windows-x64.zip", 'DependencySources/README.txt')) {
        if (!$Notes.Contains($Link)) { throw "Missing installed source reference: $Link" }
    }
    $Seen = 0
    foreach ($File in Get-ChildItem -LiteralPath $Package -File -Recurse) {
        $Name = [IO.Path]::GetRelativePath($Package, $File.FullName)
        if ($Name -match '^DependencySources[/\\]') { continue }
        $Target = $Root
        if ($Name -notmatch '^(UserPlugins|Effects|Data)[/\\]') {
            $Target = Join-Path $Root 'ReaMier/Distribution'
        }
        $Actual = Join-Path $Target $Name
        if (!(Test-Path -LiteralPath $Actual -PathType Leaf)) { throw "Missing installed payload: $Name" }
        if ((Get-Item -LiteralPath $Actual).Length -ne $File.Length -or
            ((Get-FileHash -Algorithm SHA256 -LiteralPath $Actual).Hash -ne
             (Get-FileHash -Algorithm SHA256 -LiteralPath $File.FullName).Hash)) {
            throw "Differing installed payload: $Name"
        }
        $Seen++
    }
    if ($Seen -le 0 -or !(Test-Path -LiteralPath (Join-Path $Root 'ReaMier/Distribution/licenses/InnoSetup/LICENSE'))) {
        throw 'Installed payload or Inno Setup license is missing.'
    }
    Write-Host "Verified $Seen exact payload files in $Root"
}

try {
    $Portable = Join-Path $Temp.FullName 'REAPER portable 日本語'
    Initialize-Fixture $Portable
    $Ini = Join-Path $Portable 'reaper.ini'
    $Menu = Join-Path $Portable 'reaper-menu.ini'
    $OldMenu = "[Floating toolbar 1]`r`ntitle=Preserve me`r`nitem_0=40001 Existing"
    Set-Content -LiteralPath $Menu -NoNewline -Encoding ascii -Value $OldMenu
    $Unrelated = Join-Path $Portable 'UserPlugins/other-plugin-preserve.txt'
    $Ext = Join-Path $Portable 'reaper-extstate.ini'
    Set-Content -LiteralPath $Ext -Value '[ReaMier]', 'performance=Auto,0,1,1,1024'
    $ExtHash = (Get-FileHash -LiteralPath $Ext).Hash
    $Cap = Join-Path $Portable 'ReaMier/viewer-cache-mib.txt'
    $IniHash = (Get-FileHash -LiteralPath $Ini).Hash
    $UnrelatedHash = (Get-FileHash -LiteralPath $Unrelated).Hash

    # A tiny owned executable gives Setup a real process name without running
    # another vendor's application or ending any unrelated process.
    $FakeSource = Join-Path $Temp.FullName 'reaper.c'
    $FakeExe = Join-Path $Temp.FullName 'reaper.exe'
    Set-Content -LiteralPath $FakeSource -Value '#include <windows.h>', 'int main(void) { Sleep(120000); return 0; }'
    & cl.exe /nologo "/Fo$(Join-Path $Temp.FullName 'reaper.obj')" "/Fe$FakeExe" $FakeSource
    if ($LASTEXITCODE -ne 0) { throw 'Could not build the owned REAPER process fixture.' }
    $FakeReaper = Start-Process -FilePath $FakeExe -PassThru
    if ((Invoke-Setup $Portable -VideoDocks) -eq 0) { throw 'Setup accepted a running REAPER process.' }
    $FakeReaper.Refresh()
    if ($FakeReaper.HasExited) { throw 'Setup closed the running process.' }
    if (Test-Path -LiteralPath (Join-Path $Portable 'UserPlugins/reaper_reamier.dll')) {
        throw 'Setup modified the portable resource directory while the process was running.'
    }
    if (Test-Path -LiteralPath $Cap) { throw 'Setup wrote a cache limit before process checks.' }
    if ((Get-Content -LiteralPath $Menu -Raw) -cne $OldMenu) { throw 'Setup wrote to an active menu.' }
    if ((Get-FileHash -LiteralPath $Ini).Hash -ne $IniHash) { throw 'Setup modified the running profile.' }
    Stop-Process -Id $FakeReaper.Id
    $FakeReaper.WaitForExit()
    $FakeReaper = $null

    if ((Invoke-Setup $Portable) -ne 0) { throw 'Portable install failed.' }
    Test-Payload $Portable
    $Added = Get-Content -LiteralPath $Menu -Raw
    if (!$Added.StartsWith($OldMenu) -or !$Added.Contains('[Floating toolbar 2]') -or
        !$Added.Contains('_REAMIER_LOCK_VIEWER')) { throw 'No preset in the first free native toolbar.' }
    # Removing a toolbar is a user customization, even when the slot is free again.
    Set-Content -LiteralPath $Menu -NoNewline -Encoding ascii -Value $OldMenu

    # A helper with no extension next to its parent must not find a copy
    # through the current working directory.
    $Isolated = New-Item -ItemType Directory -Path (Join-Path $Temp.FullName 'isolated/ReaMier') -Force
    $Helper = Copy-Item -LiteralPath (Join-Path $Portable 'UserPlugins/ReaMier/reamier_warmup.exe') -Destination $Isolated.FullName -PassThru
    $Missing = Start-Process -FilePath $Helper.FullName -WorkingDirectory (Join-Path $Portable 'UserPlugins') -PassThru -Wait
    if ($Missing.ExitCode -ne 2) { throw 'Warmup failed to isolate the installed extension.' }

    Test-CacheDefault $Portable
    Set-Content -LiteralPath $Cap -Value '12345' -NoNewline -Encoding ascii
    # A previous release might have installed sources here. Never overwrite
    # or recursively delete them while upgrading the binaries.
    $Legacy = Join-Path $Portable 'ReaMier/Distribution/DependencySources'
    New-Item -ItemType Directory -Path $Legacy | Out-Null
    $OldSource = Join-Path $Legacy 'source-manifest.json'
    Set-Content -LiteralPath $OldSource -Value 'prior release'
    $OldSourceHash = (Get-FileHash -LiteralPath $OldSource).Hash
    # Reinstall into the same resource directory with an earlier placeholder
    # extension but unchanged preferences and another plug-in.
    Set-Content -LiteralPath (Join-Path $Portable 'UserPlugins/reaper_reamier.dll') -Value 'Previously installed extension'
    if ((Invoke-Setup $Portable -WarmFx) -ne 0) { throw 'Portable update failed.' }
    Test-Payload $Portable -Upgrade
    if ((Get-Content -LiteralPath $Menu -Raw) -cne $OldMenu) { throw 'Setup recreated a removed toolbar.' }
    if ((Get-FileHash -LiteralPath $OldSource).Hash -ne $OldSourceHash -or
        (Get-ChildItem -LiteralPath $Legacy -Recurse -Force | Measure-Object).Count -ne 1) {
        throw 'Setup changed an existing dependency source folder.'
    }
    if ((Get-Content -LiteralPath $Cap -Raw) -cne '12345' -or (Get-FileHash -LiteralPath $Ext).Hash -ne $ExtHash) {
        throw 'Setup changed a saved cap or the explicit disk opt-out.'
    }
    if ((Get-FileHash -LiteralPath $Ini).Hash -ne $IniHash -or
        (Get-FileHash -LiteralPath $Unrelated).Hash -ne $UnrelatedHash) {
        throw 'Setup changed REAPER preferences or another plug-in.'
    }

    $Wrong = Join-Path $Temp.FullName 'Not a resource path'
    New-Item -ItemType Directory -Path $Wrong | Out-Null
    if ((Invoke-Setup $Wrong) -eq 0 -or (Get-ChildItem -LiteralPath $Wrong -Force | Measure-Object).Count -ne 0) {
        throw 'Setup did not reject an unrelated folder before copying files.'
    }
    $OptOut = Join-Path $Temp.FullName 'Without toolbar'
    Initialize-Fixture $OptOut
    if ((Invoke-Setup $OptOut -NoToolbar) -ne 0 -or (Test-Path -LiteralPath (Join-Path $OptOut 'reaper-menu.ini'))) {
        throw 'Setup ignored toolbar opt-out.'
    }

    # Opt in explicitly. Verify the inserted keys, original byte sequence,
    # backup, pre-existing audio options and absence of toolbar side effects.
    $Video = Join-Path $Temp.FullName 'Video 日本語'
    Initialize-Fixture $Video
    $Profile = Join-Path $Video 'reaper.ini'
    $Backup = "$Profile.reamier-video.bak"
    $Before = "; original 日本語`n[Reaper]`n   ; keep`ndockermode0=0`n[audioconfig]`nmode=2`nrate=48000"
    Set-Content -LiteralPath $Profile -Value $Before -Encoding utf8NoBOM -NoNewline
    $BeforeHash = (Get-FileHash -LiteralPath $Profile).Hash
    if ((Invoke-Setup $Video -VideoDocks) -ne 0) { throw 'Video layout setup failed.' }
    $After = Get-Content -LiteralPath $Profile -Raw -Encoding utf8
    $Rows = "dockermode12=2`ndockermode13=2`ndockermode14=2`ndockerwprio12=0\.60000000`ndockerwprio13=1\.65000000`ndockerwprio14=0\.75000000`ndockheight_t=[1-9][0-9]*`n"
    if (!$After.Contains("[Reaper]`ndockermode12=2`n") -or
        ($After -creplace $Rows, '') -cne $Before -or
        (Get-FileHash -LiteralPath $Backup).Hash -ne $BeforeHash -or
        (Test-Path -LiteralPath (Join-Path $Video 'reaper-menu.ini'))) {
        throw 'Video layout setup changed unrelated bytes, omitted a top docker, or missed its backup.'
    }
    # Leave user changes alone on update even after removal of all three keys.
    Set-Content -LiteralPath $Profile -Value $Before -Encoding utf8NoBOM -NoNewline
    if ((Invoke-Setup $Video -VideoDocks) -ne 0 -or
        (Get-FileHash -LiteralPath $Profile).Hash -ne $BeforeHash -or
        (Get-FileHash -LiteralPath $Backup).Hash -ne $BeforeHash) {
        throw 'Setup recreated removed docks or changed the backup.'
    }
    $Occupied = Join-Path $Temp.FullName 'Existing dock'
    Initialize-Fixture $Occupied
    $ProtectedIni = Join-Path $Occupied 'reaper.ini'
    Add-Content -LiteralPath $ProtectedIni -Value ' DockerMode13 = 3', 'dockheight_t=124'
    $ProtectedHash = (Get-FileHash -LiteralPath $ProtectedIni).Hash
    if ((Invoke-Setup $Occupied -VideoDocks) -ne 0 -or
        (Get-FileHash -LiteralPath $ProtectedIni).Hash -ne $ProtectedHash -or
        (Test-Path -LiteralPath "$ProtectedIni.reamier-video.bak")) {
        throw 'Existing docker must not be changed.'
    }

    $OwnedStandard = $true
    Initialize-Fixture $Standard
    $StandardIni = Join-Path $Standard 'reaper.ini'
    $StandardIniHash = (Get-FileHash -LiteralPath $StandardIni).Hash
    if ((Invoke-Setup) -ne 0) { throw 'Install using the default path failed.' }
    Test-Payload $Standard
    if (!(Get-Content -LiteralPath (Join-Path $Standard 'reaper-menu.ini') -Raw).Contains('[Floating toolbar 1]')) {
        throw 'No default toolbar for a new profile.'
    }
    Test-CacheDefault $Standard
    if ((Get-FileHash -LiteralPath $StandardIni).Hash -ne $StandardIniHash) {
        throw 'Setup changed preferences in the default resource folder.'
    }
    # Optional host integration. REAPER stays outside the release package.
    if ($env:REAMIER_TEST_REAPER) {
        & python "$PSScriptRoot/../host/viewer_disk_reaper.py" (Join-Path $Standard 'UserPlugins') $env:REAMIER_TEST_REAPER
        if ($LASTEXITCODE) { throw 'Viewer display cache did not survive a host restart' }
    }
    Write-Host 'Installer verified: default install, portable install and update, process/refusal checks, exact files and preserved preferences.'
} finally {
    if ($FakeReaper -and !$FakeReaper.HasExited) { Stop-Process -Id $FakeReaper.Id }
    if ($OwnedStandard -and (Test-Path -LiteralPath $Standard)) {
        Remove-Item -LiteralPath $Standard -Recurse -Force
    }
    Remove-Item -LiteralPath $Temp.FullName -Recurse -Force
}
