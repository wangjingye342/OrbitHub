#ifndef MyAppVersion
  #define MyAppVersion "3.1.0-beta.1"
#endif

[Setup]
AppId={{7B6F3E2A-4D9C-4A8E-9C1B-2E5F8A7D3C01}
AppName=OrbitHub
AppVersion={#MyAppVersion}
AppVerName=OrbitHub {#MyAppVersion}
AppPublisher=OrbitHub
AppPublisherURL=https://github.com/wangjingye342/OrbitHub
AppSupportURL=https://github.com/wangjingye342/OrbitHub/issues
AppUpdatesURL=https://github.com/wangjingye342/OrbitHub/releases
DefaultDirName={autopf}\OrbitHub
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=.
OutputBaseFilename=OrbitHub-Setup-{#MyAppVersion}
SetupIconFile=app.ico
UninstallDisplayIcon={app}\MonitorInput.exe
UninstallDisplayName=OrbitHub
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Close OrbitHub through its own message loop, including during a manual
; upgrade. Do not use Restart Manager to force-close unrelated applications.
CloseApplications=no
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; Flags: unchecked
Name: "autostart"; Description: "Start OrbitHub automatically when Windows starts"; Flags: checkedonce; Check: OfferStartupChoice

[Files]
Source: "MonitorInput.exe"; DestDir: "{app}"; Flags: ignoreversion

[InstallDelete]
; Retire only the previous installation's shortcuts when upgrading in place.
Type: files; Name: "{autoprograms}\MonitorInput.lnk"; Check: IsPreviousShortcut('autoprograms')
Type: files; Name: "{autodesktop}\MonitorInput.lnk"; Check: IsPreviousShortcut('autodesktop')

[Icons]
Name: "{autoprograms}\OrbitHub"; Filename: "{app}\MonitorInput.exe"
Name: "{autodesktop}\OrbitHub"; Filename: "{app}\MonitorInput.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "MonitorInputSwitcher"; ValueData: """{app}\MonitorInput.exe"""; Check: AllowStartupEntry; Flags: uninsdeletevalue

[Run]
Filename: "{app}\MonitorInput.exe"; Description: "Launch OrbitHub"; Flags: nowait postinstall skipifsilent
Filename: "{app}\MonitorInput.exe"; Flags: nowait skipifnotsilent; Check: LaunchAfterUpgrade

[Code]
const
  WM_CLOSE = $0010;

var
  Upgrading, StartupEnabled: Boolean;

function IsPreviousShortcut(Location: String): Boolean;
var
  Shell, Link: Variant;
  Filename: String;
begin
  Result := False;
  Filename := ExpandConstant('{' + Location + '}\MonitorInput.lnk');
  if FileExists(Filename) then
  begin
    try
      Shell := CreateOleObject('WScript.Shell');
      Link := Shell.CreateShortcut(Filename);
      Result := CompareText(Link.TargetPath, ExpandConstant('{app}\MonitorInput.exe')) = 0;
    except
      { Leave the original link untouched if Windows cannot resolve its target. }
    end;
  end;
end;

function OfferStartupChoice: Boolean;
begin
  Result := not FileExists(ExpandConstant('{app}\MonitorInput.exe'));
end;

function AllowStartupEntry: Boolean;
begin
  { The in-app preference is more recent than a previous installer task. }
  if Upgrading then
    Result := StartupEnabled
  else
    Result := WizardIsTaskSelected('autostart');
end;

function LaunchAfterUpgrade: Boolean;
begin
  Result := ExpandConstant('{param:NoLaunch|0}') <> '1';
end;

function CloseRunningApp: Boolean;
var
  Wnd: HWND;
  Tries: Integer;
begin
  Wnd := FindWindowByClassName('MonitorInputSwitcherWnd');
  if Wnd <> 0 then
    PostMessage(Wnd, WM_CLOSE, 0, 0);
  for Tries := 0 to 149 do
  begin
    if not CheckForMutexes('Local\MonitorInputSwitcher_Instance') then
    begin
      Result := True;
      Exit;
    end;
    if Wnd = 0 then
    begin
      Wnd := FindWindowByClassName('MonitorInputSwitcherWnd');
      if Wnd <> 0 then PostMessage(Wnd, WM_CLOSE, 0, 0);
    end;
    Sleep(100);
  end;
  Result := False;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Upgrading := FileExists(ExpandConstant('{app}\MonitorInput.exe'));
  StartupEnabled := RegValueExists(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'MonitorInputSwitcher');
  if CloseRunningApp then
    Result := ''
  else
    Result := 'Please quit OrbitHub and try again.';
end;

function InitializeUninstall(): Boolean;
begin
  Result := CloseRunningApp;
end;
