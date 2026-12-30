; SPDX-License-Identifier: GPL-3.0-or-later
; Compile from an already-tested package via tools/build_windows_installer.ps1.
#ifndef PackageDir
  #error Pass PackageDir (the staged Windows package)
#endif
#ifndef ReleaseVersion
  #error Pass ReleaseVersion (the CMake project version)
#endif
#ifndef InnoLicense
  #error Pass InnoLicense (the verified compiler license)
#endif
#ifndef SetupOutput
  #error Pass SetupOutput (the installer output directory)
#endif

[Setup]
AppId=ReaMier.REAPER.ResourceInstaller
AppName=ReaMier
AppVersion={#ReleaseVersion}
VersionInfoVersion={#ReleaseVersion}
AppPublisher=ReaMier project
AppPublisherURL=https://github.com/zkamiyama/ReaMier
DefaultDirName={userappdata}\REAPER
UsePreviousAppDir=no
UsePreviousTasks=no
DisableDirPage=no
DisableProgramGroupPage=yes
AppendDefaultDirName=no
AllowUNCPath=no
DisableWelcomePage=no
Uninstallable=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
CloseApplications=no
RestartApplications=no
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
OutputDir={#SetupOutput}
OutputBaseFilename=ReaMier-windows-x64-setup

[Messages]
SelectDirDesc=Choose the REAPER resource folder.
SelectDirLabel3=Setup will install ReaMier into the folder below. Use Options > Show REAPER resource path in REAPER to find your standard or portable resource folder.

[Tasks]
Name: "toolbar"; Description: "Add ReaMier to a free REAPER toolbar slot (first setup only)"
Name: "warmfx"; Description: "Prepare the Vulkan cache for Slang effects (adds time to setup)"; Flags: unchecked

[Files]
; Update only the extension's files. The optional post-install task adds a
; missing toolbar without changing existing menu entries.
Source: "{#PackageDir}\UserPlugins\reaper_reamier.dll"; DestDir: "{app}\UserPlugins"; Flags: ignoreversion
Source: "{#PackageDir}\UserPlugins\FX\ReaMier.clap"; DestDir: "{app}\UserPlugins\FX"; Flags: ignoreversion
Source: "{#PackageDir}\UserPlugins\ReaMier\*"; DestDir: "{app}\UserPlugins\ReaMier"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PackageDir}\Effects\ReaMier\*"; DestDir: "{app}\Effects\ReaMier"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PackageDir}\Data\toolbar_icons\toolbar_reamier_*.png"; DestDir: "{app}\Data\toolbar_icons"; Flags: ignoreversion recursesubdirs
; The matching Windows ZIP carries DependencySources. Keep its versioned
; download link in docs/release-notes.md and all runtime notices here.
; Leave source folders from earlier installations untouched.
Source: "{#PackageDir}\LICENSE"; DestDir: "{app}\ReaMier\Distribution"; Flags: ignoreversion
Source: "{#PackageDir}\README.md"; DestDir: "{app}\ReaMier\Distribution"; Flags: ignoreversion
Source: "{#PackageDir}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}\ReaMier\Distribution"; Flags: ignoreversion
Source: "{#PackageDir}\licenses\*"; DestDir: "{app}\ReaMier\Distribution\licenses"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PackageDir}\docs\*"; DestDir: "{app}\ReaMier\Distribution\docs"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PackageDir}\tools\*"; DestDir: "{app}\ReaMier\Distribution\tools"; Flags: ignoreversion recursesubdirs createallsubdirs
; Compiler license from the verified Inno Setup installation.
Source: "{#InnoLicense}"; DestDir: "{app}\ReaMier\Distribution\licenses\InnoSetup"; DestName: "LICENSE"; Flags: ignoreversion

[Code]
function ResourceDirectoryProblem: String;
begin
  Result := '';
  if not FileExists(AddBackslash(WizardDirValue) + 'reaper.ini') then
    Result := 'This does not look like an initialized REAPER resource folder (reaper.ini is missing). Run REAPER once and use Options > Show REAPER resource path.';
end;

function ReaperProcessState: Integer;
var
  Locator, Services, Processes: Variant;
begin
  { 0: no REAPER process; 1: REAPER is running; -1: could not establish safety.
    A running process is not terminated, restarted, or asked to save by Setup. }
  Result := -1;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Services := Locator.ConnectServer('.', 'root\CIMV2');
    Processes := Services.ExecQuery('SELECT Name FROM Win32_Process WHERE Name = ''reaper.exe''');
    if Processes.Count > 0 then
      Result := 1
    else
      Result := 0;
  except
    Log('Could not check whether REAPER is running: ' + GetExceptionMessage);
  end;
end;

function ReaperProcessProblem: String;
begin
  case ReaperProcessState of
    0: Result := '';
    1: Result := 'REAPER is still running. Save your projects and exit REAPER normally before continuing.';
  else
    Result := 'Setup could not check whether REAPER is running. No files have been changed.';
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Problem: String;
begin
  Result := True;
  if CurPageID = wpSelectDir then begin
    Problem := ResourceDirectoryProblem;
    if Problem <> '' then begin
      if not WizardSilent then MsgBox(Problem, mbError, MB_OK);
      Result := False;
    end;
  end;
  if (CurPageID = wpReady) and not WizardSilent then begin
    Problem := ReaperProcessProblem;
    while Problem <> '' do begin
      if MsgBox(Problem, mbError, MB_RETRYCANCEL) <> IDRETRY then begin
        Result := False;
        Exit;
      end;
      Problem := ReaperProcessProblem;
    end;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  NeedsRestart := False;
  Result := ResourceDirectoryProblem;
  if Result = '' then
    Result := ReaperProcessProblem;
end;

function GetPhysicallyInstalledSystemMemory(var TotalKiB: Int64): Integer;
  external 'GetPhysicallyInstalledSystemMemory@kernel32.dll stdcall';

procedure SaveViewerDefault;
var
  Snapshot: String;
  TotalKiB: Int64;
begin
  { Persist only the Auto default, never REAPER's profile or a user's limit.
    If unavailable the extension measures total memory at startup. }
  Snapshot := ExpandConstant('{app}\ReaMier\viewer-cache-mib.txt');
  if FileExists(Snapshot) then Exit;
  TotalKiB := 0;
  if (GetPhysicallyInstalledSystemMemory(TotalKiB) <> 0) and (TotalKiB >= 2048) then begin
    if not SaveStringToFile(Snapshot, AnsiString(IntToStr(TotalKiB div 2048)), False) then
      Log('Could not save Viewer cache default. Will use startup memory detection.');
  end else
    Log('Installed RAM unavailable. Will use startup memory detection.');
end;

procedure SetupToolbar;
var
  Choice, Folder, Value: String;
  ResultCode: Integer;
begin
  { Respect a previous opt-out or a toolbar the user has since removed. }
  Choice := ExpandConstant('{app}\ReaMier\toolbar-setup.txt');
  if FileExists(Choice) then Exit;
  Value := 'skipped';
  if WizardIsTaskSelected('toolbar') then begin
    if ReaperProcessState <> 0 then Exit;
    Folder := ExpandConstant('{app}\UserPlugins\ReaMier');
    if not ExecAsOriginalUser(AddBackslash(Folder) + 'reamier_toolbar.exe', '', Folder,
                              SW_HIDE, ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) then begin
      Log('Native toolbar not installed. Result: ' + IntToStr(ResultCode));
      if not WizardSilent then
        MsgBox('Could not add the toolbar. Check for a free slot, then close REAPER and run UserPlugins\ReaMier\reamier_toolbar.exe.', mbInformation, MB_OK);
      Exit;
    end;
    Value := 'installed';
  end;
  if not SaveStringToFile(Choice, AnsiString(Value), False) then
    Log('Could not remember the toolbar setup choice.');
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode: Integer;
  Folder: String;
begin
  if CurStep <> ssPostInstall then Exit;
  SaveViewerDefault;
  try
    SetupToolbar;
  except
    Log('Optional toolbar setup failed: ' + GetExceptionMessage);
  end;
  if not WizardIsTaskSelected('warmfx') then Exit;
  if ReaperProcessState <> 0 then begin
    Log('Skipping effect warmup because REAPER may be running.');
    Exit;
  end;
  WizardForm.StatusLabel.Caption := 'Preparing the Vulkan cache for Slang effects...';
  Folder := ExpandConstant('{app}\UserPlugins\ReaMier');
  { Driver availability and cache permissions must never block installation. }
  try
    if ExecAsOriginalUser(AddBackslash(Folder) + 'reamier_warmup.exe', '', Folder,
                          SW_HIDE, ewWaitUntilTerminated, ResultCode) then
      Log('ReaMier effect warmup result: ' + IntToStr(ResultCode))
    else
      Log('Could not start effect warmup: ' + SysErrorMessage(ResultCode));
  except
    Log('Optional effect warmup failed: ' + GetExceptionMessage);
  end;
end;
