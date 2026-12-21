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

function Invoke-Setup([string]$Destination = '') {
    $script:Pass++
    $Log = Join-Path $Temp.FullName ("setup-{0}.log" -f $script:Pass)
    $SetupArgs = @('/SP-', '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/LOG="{0}"' -f $Log))
    if ($Destination) { $SetupArgs += ('/DIR="{0}"' -f $Destination) }
    $Process = Start-Process -FilePath $Installer -ArgumentList $SetupArgs -Wait -PassThru
    if (Test-Path -LiteralPath $Log) { Get-Content -LiteralPath $Log -Tail 6 | Write-Host }
    return $Process.ExitCode
}
function Initialize-Fixture([string]$Root) {
    New-Item -ItemType Directory -Path $Root | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $Root 'UserPlugins') | Out-Null
    Set-Content -LiteralPath (Join-Path $Root 'reaper.ini') -Value '[reaper]', 'example_fixture=unchanged'
    Set-Content -LiteralPath (Join-Path $Root 'UserPlugins/other-plugin-preserve.txt') -Value 'Unrelated plug-in'
}
function Test-Payload([string]$Root) {
    $Seen = 0
    foreach ($File in Get-ChildItem -LiteralPath $Package -File -Recurse) {
        $Name = [IO.Path]::GetRelativePath($Package, $File.FullName)
        $Target = $Root
        if ($Name -notmatch '^(UserPlugins|Effects)[/\\]') {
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
    $Distribution = Join-Path $Root 'ReaMier/Distribution'
    if (!(Test-Path -LiteralPath (Join-Path $Distribution 'DISTRIBUTION-SOURCES.md') -PathType Leaf) -or
        (Test-Path -LiteralPath (Join-Path $Distribution 'DependencySources')) -or
        (Get-ChildItem -LiteralPath $Root -File -Recurse | Where-Object {
            $_.Name -match '\.(tar(?:\.(gz|xz|bz2|zst))?|tgz|txz|tbz2|zip|7z)$'
        } | Select-Object -First 1)) {
        throw 'Installer must deliver source directions, not source archives.'
    }
    Write-Host "Verified $Seen exact runtime payload files in $Root, without source archives"
}

try {
    $Portable = Join-Path $Temp.FullName 'REAPER portable 日本語'
    Initialize-Fixture $Portable
    $Ini = Join-Path $Portable 'reaper.ini'
    $Unrelated = Join-Path $Portable 'UserPlugins/other-plugin-preserve.txt'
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
    if ((Invoke-Setup $Portable) -eq 0) { throw 'Setup accepted a running REAPER process.' }
    $FakeReaper.Refresh()
    if ($FakeReaper.HasExited) { throw 'Setup closed the running process.' }
    if (Test-Path -LiteralPath (Join-Path $Portable 'UserPlugins/reaper_reamier.dll')) {
        throw 'Setup modified the portable resource directory while the process was running.'
    }
    Stop-Process -Id $FakeReaper.Id
    $FakeReaper.WaitForExit()
    $FakeReaper = $null

    if ((Invoke-Setup $Portable) -ne 0) { throw 'Portable install failed.' }
    Test-Payload $Portable

    # Reinstall into the same resource directory with an earlier placeholder
    # extension but unchanged preferences and another plug-in.
    Set-Content -LiteralPath (Join-Path $Portable 'UserPlugins/reaper_reamier.dll') -Value 'Previously installed extension'
    if ((Invoke-Setup $Portable) -ne 0) { throw 'Portable update failed.' }
    Test-Payload $Portable
    if ((Get-FileHash -LiteralPath $Ini).Hash -ne $IniHash -or
        (Get-FileHash -LiteralPath $Unrelated).Hash -ne $UnrelatedHash) {
        throw 'Setup changed REAPER preferences or another plug-in.'
    }

    $Wrong = Join-Path $Temp.FullName 'Not a resource path'
    New-Item -ItemType Directory -Path $Wrong | Out-Null
    if ((Invoke-Setup $Wrong) -eq 0 -or (Get-ChildItem -LiteralPath $Wrong -Force | Measure-Object).Count -ne 0) {
        throw 'Setup did not reject an unrelated folder before copying files.'
    }

    $OwnedStandard = $true
    Initialize-Fixture $Standard
    $StandardIni = Join-Path $Standard 'reaper.ini'
    $StandardIniHash = (Get-FileHash -LiteralPath $StandardIni).Hash
    if ((Invoke-Setup) -ne 0) { throw 'Install using the default path failed.' }
    Test-Payload $Standard
    if ((Get-FileHash -LiteralPath $StandardIni).Hash -ne $StandardIniHash) {
        throw 'Setup changed preferences in the default resource folder.'
    }
    Write-Host 'Installer verified: default install, portable install and update, process/refusal checks, exact files and preserved preferences.'
} finally {
    if ($FakeReaper -and !$FakeReaper.HasExited) { Stop-Process -Id $FakeReaper.Id }
    if ($OwnedStandard -and (Test-Path -LiteralPath $Standard)) {
        Remove-Item -LiteralPath $Standard -Recurse -Force
    }
    Remove-Item -LiteralPath $Temp.FullName -Recurse -Force
}
