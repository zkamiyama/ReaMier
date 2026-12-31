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
Name: "videodocks"; Description: "Prepare three unused top docks for Video (backs up reaper.ini, skips existing layouts)"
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

function NativeScreenHeight(Index: Integer): Integer;
  external 'GetSystemMetrics@user32.dll stdcall';
function ReplaceProfile(Original, Staged, Backup: String; Flags, Exclude, Reserved: Integer): Integer;
  external 'ReplaceFileW@kernel32.dll stdcall';

function VideoDocksRequested: Boolean;
var
  I, Split: Integer;
  Arg, Switch, Names: String;
begin
  Result := False;
  if not WizardIsTaskSelected('videodocks') then Exit;
  if not WizardSilent then begin
    Result := True;
    Exit;
  end;
  { Existing unattended deployments never acquire a new default task. }
  for I := 1 to ParamCount do begin
    Arg := Lowercase(ParamStr(I));
    Split := Pos('=', Arg);
    if Split > 0 then begin
      Switch := Copy(Arg, 1, Split - 1);
      Names := ',' + Copy(Arg, Split + 1, Length(Arg)) + ',';
      if ((Switch = '/tasks') or (Switch = '/mergetasks')) and
         (Pos(',videodocks,', Names) > 0) then Result := True;
    end;
  end;
end;

function HasSavedLayout(const Profile: String): Boolean;
begin
  Result := (GetIniString('ReaMier.UI', 'Video.slot', '0', Profile) <> '0') or
            (GetIniString('ReaMier.UI', 'Compositing.slot', '0', Profile) <> '0') or
            (GetIniString('ReaMier.UI', 'layout2.Video.project', '', Profile) <> '') or
            (GetIniString('ReaMier.UI', 'layout2.Video.controls', '', Profile) <> '') or
            (GetIniString('ReaMier.UI', 'layout2.Video.viewer', '', Profile) <> '') or
            (GetIniString('ReaMier.UI', 'layout2.Video.floating', '', Profile) <> '');
end;

function VideoProfile(const Source: String; var InsertAt: Integer; var Rows: String): Boolean;
var
  Section, Line, Key, Value, EOL: String;
  I, First, Eq, Slot, Side, Height: Integer;
  HasHeight: Boolean;
begin
  Result := False;
  if Pos(#0, Source) <> 0 then Exit;
  Section := '';
  HasHeight := False;
  InsertAt := 0;
  I := 1;
  while I <= Length(Source) do begin
    First := I;
    while I <= Length(Source) do begin
      if Source[I] = #10 then Break;
      I := I + 1;
    end;
    Line := Lowercase(Trim(Copy(Source, First, I - First)));
    if Pos(#13, Line) <> 0 then Exit;
    if Copy(Line, 1, 1) = '[' then begin
      if Copy(Line, Length(Line), 1) <> ']' then Exit;
      Section := Trim(Copy(Line, 2, Length(Line) - 2));
      if Section = 'reaper' then begin
        if (InsertAt <> 0) or (I > Length(Source)) then Exit;
        InsertAt := I + 1;
        EOL := #10;
        if Source[I - 1] = #13 then EOL := #13#10;
      end;
    end else begin
      Eq := Pos('=', Line);
      if Eq > 1 then begin
        Key := Trim(Copy(Line, 1, Eq - 1));
        Value := Trim(Copy(Line, Eq + 1, Length(Line)));
        if Section = 'reaper' then begin
          if Key = 'dockheight_t' then HasHeight := True;
          { Never take a docker whose mode, width or tab order is saved. }
          if Pos('docker', Key) = 1 then begin
            Slot := StrToIntDef(Copy(Key, Length(Key) - 1, 2), -1);
            if (Slot >= 12) and (Slot <= 14) then Exit;
            if Pos('dockermode', Key) = 1 then begin
              Side := StrToIntDef(Value, -1);
              if (Side < 0) or ((Side and 3) = 2) then Exit;
            end;
          end;
        end;
        if Section = 'reaperdockpref' then begin
          { A panel can retain its assignment even if its docker is hidden. }
          First := Length(Value);
          while First > 0 do begin
            if Value[First] <= ' ' then Break;
            First := First - 1;
          end;
          Slot := StrToIntDef(Copy(Value, First + 1, Length(Value)), -1);
          if (Slot >= 12) and (Slot <= 14) then Exit;
        end;
      end;
    end;
    I := I + 1;
  end;
  if InsertAt = 0 then Exit;
  Rows := 'dockermode12=2' + EOL + 'dockermode13=2' + EOL + 'dockermode14=2' + EOL +
          'dockerwprio12=0.60000000' + EOL + 'dockerwprio13=1.65000000' + EOL +
          'dockerwprio14=0.75000000' + EOL;
  if not HasHeight then begin
    Height := NativeScreenHeight(17) * 2 div 5; { SM_CYFULLSCREEN }
    if Height <= 0 then Height := ScaleY(360);
    Rows := Rows + 'dockheight_t=' + IntToStr(Height) + EOL;
  end;
  Result := True;
end;

procedure SetupVideoDocks;
var
  Profile, Backup, Prefs, Stage, FileName, Source, Rows, Digest: String;
  Bytes, Added, Updated: AnsiString;
  Size, I, InsertAt: Integer;
begin
  if not VideoDocksRequested then Exit;
  Profile := ExpandConstant('{app}\reaper.ini');
  Backup := Profile + '.reamier-video.bak';
  Prefs := ExpandConstant('{app}\reaper-extstate.ini');
  if FileExists(Backup) or HasSavedLayout(Prefs) then Exit;
  if not FileSize(Profile, Size) or (Size <= 0) or (Size > 2097152) then Exit;
  if not LoadStringFromFile(Profile, Bytes) then Exit;
  Digest := GetSHA256OfString(Bytes);
  { One character per byte for locating ASCII section and key names only.
    Never transcode the profile. Even comments in an unknown code page
    remain byte-identical when inserting the new ASCII keys. }
  if Length(Bytes) <> Size then Exit;
  SetLength(Source, Size);
  for I := 1 to Size do begin
    if Ord(Bytes[I]) < 128 then Source[I] := Chr(Ord(Bytes[I]))
    else Source[I] := '?';
  end;
  if Size >= 3 then
    if (Ord(Bytes[1]) = 239) and (Ord(Bytes[2]) = 187) and (Ord(Bytes[3]) = 191) then begin
      Source[1] := ' ';
      Source[2] := ' ';
      Source[3] := ' ';
    end;
  if not VideoProfile(Source, InsertAt, Rows) then Exit;
  Added := AnsiString(Rows);
  Updated := Bytes;
  SetLength(Updated, Size + Length(Added));
  for I := Size downto InsertAt do Updated[I + Length(Added)] := Bytes[I];
  for I := 1 to Length(Added) do Updated[InsertAt + I - 1] := Added[I];
  Stage := Profile + '.reamier-video-stage';
  if not CreateDir(Stage) then Exit;
  FileName := AddBackslash(Stage) + 'video.ini';
  try
    if not SaveStringToFile(FileName, Updated, False) then Exit;
    if GetSHA256OfFile(FileName) <> GetSHA256OfString(Updated) then Exit;
    if (ReaperProcessState <> 0) or HasSavedLayout(Prefs) or FileExists(Backup) or
       (GetSHA256OfFile(Profile) <> Digest) then Exit;
    if ReplaceProfile(Profile, FileName, Backup, 0, 0, 0) <> 0 then
      Log('Prepared three Video dockers. Previous profile: ' + Backup)
    else
      Log('Could not prepare the optional Video layout.');
  finally
    DeleteFile(FileName);
    RemoveDir(Stage);
  end;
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
    SetupVideoDocks;
  except
    Log('Optional Video setup skipped: ' + GetExceptionMessage);
  end;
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
