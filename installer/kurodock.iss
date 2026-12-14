; Kuro Dock installer (Inno Setup 6). Copies the plugin into an OBS Studio folder.
; Build:  ISCC /DMyAppVersion=0.1.1 /DStageDir=<folder> installer\kurodock.iss
;         StageDir has the release zip's layout: obs-plugins\64bit\kuro-scenes.dll
;         and data\obs-plugins\kuro-scenes\, so the zip and the installer ship the same files.
; Output: build_x64\KuroDock-Setup-<version>.exe

#ifndef MyAppVersion
  #define MyAppVersion "0.0.0"
#endif
#ifndef StageDir
  #define StageDir "..\build_x64\pkg"
#endif

#define MyAppName "Kuro Dock"
#define MyAppURL "https://github.com/Kurohiko-id/Kurodock"

[Setup]
AppId={{7C2E5B9A-4D1F-4E8B-9A63-2F0C5D8E1B47}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher=Kurohiko
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
AppUpdatesURL={#MyAppURL}/releases
; The "app folder" is the OBS Studio folder; see GetObsDir below.
DefaultDirName={code:GetObsDir}
AppendDefaultDirName=no
DirExistsWarning=no
UsePreviousAppDir=yes
DisableProgramGroupPage=yes
; OBS usually lives in Program Files. A portable OBS elsewhere also works.
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=commandline
UninstallFilesDir={app}\data\obs-plugins\kuro-scenes\uninstall
UninstallDisplayName={#MyAppName} (OBS plugin)
SetupIconFile=kurodock.ico
Compression=lzma2
SolidCompression=yes
OutputDir=..\build_x64
OutputBaseFilename=KuroDock-Setup-{#MyAppVersion}
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
SelectDirLabel3=Setup will install [name] into the OBS Studio folder below.
SelectDirBrowseLabel=This should be the folder that holds "bin", "data" and "obs-plugins". To pick another OBS (for example a portable one), click Browse.

[Files]
Source: "{#StageDir}\obs-plugins\64bit\kuro-scenes.dll"; DestDir: "{app}\obs-plugins\64bit"; Flags: ignoreversion
Source: "{#StageDir}\data\obs-plugins\kuro-scenes\*"; DestDir: "{app}\data\obs-plugins\kuro-scenes"; Flags: ignoreversion recursesubdirs createallsubdirs

[Code]
{ OBS's own installer records its folder here. }
function GetObsDir(Param: String): String;
begin
  if not RegQueryStringValue(HKLM, 'SOFTWARE\OBS Studio', '', Result) then
    Result := ExpandConstant('{commonpf64}\obs-studio');
end;

function IsObsFolder(const Dir: String): Boolean;
begin
  Result := FileExists(AddBackslash(Dir) + 'bin\64bit\obs64.exe');
end;

{ True only for an OBS started from this folder: another OBS on the PC
  (a portable copy, say) does not lock these files. }
function ObsRunning(const Dir: String): Boolean;
var
  Code: Integer;
  Txt: AnsiString;
  Tmp: String;
begin
  Tmp := ExpandConstant('{tmp}\obs-check.txt');
  Exec(ExpandConstant('{cmd}'), '/C powershell -NoProfile -Command "Get-Process obs64 -ErrorAction SilentlyContinue | ForEach-Object Path" > "' + Tmp + '"',
    '', SW_HIDE, ewWaitUntilTerminated, Code);
  Result := LoadStringFromFile(Tmp, Txt) and
    (Pos(Lowercase(AddBackslash(Dir) + 'bin\64bit\obs64.exe'), Lowercase(String(Txt))) > 0);
end;

{ Asks until OBS is closed. Silent runs cannot ask, so they just fail. }
function WaitForObs(const Dir: String; Silent: Boolean): Boolean;
begin
  Result := True;
  while ObsRunning(Dir) do
    if Silent or (MsgBox('Please close OBS Studio, then click OK.', mbInformation, MB_OKCANCEL) = IDCANCEL) then
    begin
      Result := False;
      Exit;
    end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpSelectDir) and not IsObsFolder(WizardDirValue) then
    Result := MsgBox('OBS Studio was not found in this folder (bin\64bit\obs64.exe is missing).' + #13#10 + #13#10 +
      'Install here anyway?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
end;

{ Major version of obs64.exe in Dir, or 0 if it cannot be read. }
function ObsMajor(const Dir: String): Integer;
var
  MS, LS: Cardinal;
begin
  Result := 0;
  if GetVersionNumbers(AddBackslash(Dir) + 'bin\64bit\obs64.exe', MS, LS) then
    Result := MS shr 16;
end;

{ The plugin DLL is locked while OBS runs. It also needs OBS 31 or newer:
  older OBS refuses to load it. }
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Major: Integer;
begin
  Result := '';
  Major := ObsMajor(WizardDirValue);
  if (Major > 0) and (Major < 31) then
    Result := 'Kuro Dock needs OBS Studio 31 or newer. This OBS is version ' + IntToStr(Major) + '.' + #13#10 +
      'Update OBS from obsproject.com, then run Setup again.'
  else if not WaitForObs(WizardDirValue, WizardSilent) then
    Result := 'OBS Studio is still running. Close it and run Setup again.';
end;

function InitializeUninstall: Boolean;
begin
  Result := WaitForObs(ExpandConstant('{app}'), UninstallSilent);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpFinished then
    WizardForm.FinishedLabel.Caption := 'Kuro Dock is installed.' + #13#10 + #13#10 +
      'Start OBS and open Kuro Scenes, Kuro Bar and Kuro Notes from the Docks menu.' + #13#10 + #13#10 +
      'Support the developer: kurohiko.id, ko-fi.com/kurohikoid, saweria.co/Kurohiko' + #13#10 +
      'Game top-ups: kurohikotopup.com';
end;
