#ifndef MyAppVersion
  #define MyAppVersion "3.0.0-beta.1"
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
DefaultDirName={autopf}\MonitorInput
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
AppMutex=Local\MonitorInputSwitcher_Instance
CloseApplications=force
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; Flags: unchecked
Name: "autostart"; Description: "Start OrbitHub automatically when Windows starts"; Flags: checkedonce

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
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "MonitorInputSwitcher"; ValueData: """{app}\MonitorInput.exe"""; Tasks: autostart; Check: AllowStartupEntry; Flags: uninsdeletevalue

[Run]
Filename: "{app}\MonitorInput.exe"; Description: "Launch OrbitHub"; Flags: nowait postinstall skipifsilent
Filename: "{app}\MonitorInput.exe"; Flags: nowait skipifnotsilent

[Code]
const
  WM_CLOSE = $0010;

var
  SilentUpgrade: Boolean;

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

function AllowStartupEntry: Boolean;
begin
  { An in-app upgrade must not undo a later opt-out in the tray settings. }
  Result := (not SilentUpgrade) or
    RegValueExists(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'MonitorInputSwitcher');
end;

procedure CloseRunningApp;
var
  Wnd: HWND;
  Tries: Integer;
begin
  Wnd := FindWindowByClassName('MonitorInputSwitcherWnd');
  if Wnd <> 0 then
  begin
    PostMessage(Wnd, WM_CLOSE, 0, 0);
    Tries := 0;
    while (FindWindowByClassName('MonitorInputSwitcherWnd') <> 0) and (Tries < 30) do
    begin
      Sleep(100);
      Tries := Tries + 1;
    end;
    Sleep(250);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  SilentUpgrade := WizardSilent and FileExists(ExpandConstant('{app}\MonitorInput.exe'));
  CloseRunningApp;
  Result := '';
end;

function InitializeUninstall(): Boolean;
begin
  CloseRunningApp;
  Result := True;
end;
