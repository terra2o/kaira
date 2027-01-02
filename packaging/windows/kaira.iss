; SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
; SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MyAppVersion
  #define MyAppVersion "0.105.0"
#endif

#ifndef StagingDir
  #define StagingDir "staging"
#endif

[Setup]
; fixed GUID so future versions upgrade the same per-user installation
AppId={{8F3D4B7A-6C2E-4E1A-9A5D-2B7F1E8C4A90}
AppName=Kaira
AppVersion={#MyAppVersion}
AppPublisher=M. Taha "terra2o" Kircali
AppPublisherURL=https://github.com/terra2o/kaira
AppSupportURL=https://github.com/terra2o/kaira/issues
AppUpdatesURL=https://github.com/terra2o/kaira/releases
DefaultDirName={localappdata}\Programs\Kaira
UsePreviousAppDir=yes
DefaultGroupName=Kaira
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
CloseApplicationsFilter=kaira_editor.exe,kaira_runtime_runner.exe,kaira_export.exe,kaira_asset_pipeline.exe
RestartApplications=no
OutputBaseFilename=kaira-setup-x86_64
Compression=lzma2/normal
SolidCompression=yes
WizardStyle=modern
ChangesEnvironment=yes
SetupIconFile=..\..\editor\icons\io.github.terra2o.kaira.ico
UninstallDisplayIcon={app}\bin\kaira_editor.exe
LicenseFile={#StagingDir}\LICENSE

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "addtopath"; Description: "Add Kaira CLI tools to your user PATH"; GroupDescription: "Additional options:"; Flags: unchecked

[Files]
Source: "{#StagingDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Kaira"; Filename: "{app}\bin\kaira_editor.exe"; WorkingDir: "{app}\bin"
Name: "{autodesktop}\Kaira"; Filename: "{app}\bin\kaira_editor.exe"; WorkingDir: "{app}\bin"; Tasks: desktopicon

[Run]
Filename: "{app}\bin\kaira_editor.exe"; Description: "Launch Kaira"; Flags: nowait postinstall skipifsilent runasoriginaluser
; relaunch deterministically when invoked by the in-app updater with /SILENT /relaunch=1
Filename: "{app}\bin\kaira_editor.exe"; Flags: nowait runasoriginaluser; Check: ShouldRelaunchAfterUpdate

[Code]
function ShouldRelaunchAfterUpdate: Boolean;
begin
  Result := ExpandConstant('{param:relaunch|0}') = '1';
end;

procedure WriteInstallInfo;
var
  JsonPath: String;
  JsonContent: String;
begin
  JsonPath := ExpandConstant('{app}\install-info.json');
  JsonContent := '{' + #13#10 +
    '  "install_method": "windows-inno",' + #13#10 +
    '  "version": "{#MyAppVersion}",' + #13#10 +
    '  "arch": "x86_64"' + #13#10 +
    '}' + #13#10;
  SaveStringToFile(JsonPath, JsonContent, False);
end;

function PathContainsEntry(const PathValue, Entry: String): Boolean;
begin
  Result := Pos(';' + Uppercase(Entry) + ';', ';' + Uppercase(PathValue) + ';') > 0;
end;

procedure AddToUserPath(const Entry: String);
var
  CurrentPath: String;
begin
  if not RegQueryStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', CurrentPath) then
    CurrentPath := '';
  if PathContainsEntry(CurrentPath, Entry) then
    exit;
  if (CurrentPath <> '') and (Copy(CurrentPath, Length(CurrentPath), 1) <> ';') then
    CurrentPath := CurrentPath + ';';
  RegWriteExpandStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', CurrentPath + Entry);
end;

procedure RemoveFromUserPath(const Entry: String);
var
  CurrentPath: String;
  NewPath: String;
  Segment: String;
  SepPos: Integer;
begin
  if not RegQueryStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', CurrentPath) then
    exit;
  NewPath := '';
  while CurrentPath <> '' do
  begin
    SepPos := Pos(';', CurrentPath);
    if SepPos > 0 then
    begin
      Segment := Copy(CurrentPath, 1, SepPos - 1);
      Delete(CurrentPath, 1, SepPos);
    end
    else
    begin
      Segment := CurrentPath;
      CurrentPath := '';
    end;
    if (Segment <> '') and (CompareText(Segment, Entry) <> 0) then
    begin
      if NewPath <> '' then
        NewPath := NewPath + ';';
      NewPath := NewPath + Segment;
    end;
  end;
  RegWriteExpandStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', NewPath);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    WriteInstallInfo;
    if WizardIsTaskSelected('addtopath') then
      AddToUserPath(ExpandConstant('{app}\bin'));
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
  begin
    RemoveFromUserPath(ExpandConstant('{app}\bin'));
    DeleteFile(ExpandConstant('{app}\install-info.json'));
  end;
end;
