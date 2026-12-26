[Setup]
AppId=twitch-second-obs-plugin
AppName=Twitch Second Stream ({#Edition})
AppVersion={#Version}
AppPublisher=KoHanGL
DefaultDirName={commonappdata}\obs-studio\plugins\twitch-second
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
OutputDir=installer
OutputBaseFilename=twitch-second-{#Edition}-setup
UninstallDisplayName=Twitch Second Stream

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "uk"; MessagesFile: "compiler:Languages\Ukrainian.isl"

[CustomMessages]
en.CloseObs=Close OBS first, then run the installer again.
ru.CloseObs=Сначала закройте OBS, затем запустите установку снова.
uk.CloseObs=Спочатку закрийте OBS, потім запустіть встановлення знову.

[Files]
Source: "dist\twitch-second\twitch-second.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "dist\twitch-second\twitch-link.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "data\locale\*.ini"; DestDir: "{app}\data\locale"; Flags: ignoreversion

[Code]
function ObsRunning(): Boolean;
var
  Code: Integer;
begin
  Result := Exec(ExpandConstant('{cmd}'), '/C tasklist /FI "IMAGENAME eq obs64.exe" | find /I "obs64.exe"',
    '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Tries: Integer;
begin
  Result := '';
  // При обновлении из плагина OBS ещё закрывается — ждём до минуты.
  if ExpandConstant('{param:WAITOBS|0}') = '1' then
    for Tries := 1 to 60 do
      if ObsRunning() then
        Sleep(1000);
  if ObsRunning() then
    Result := CustomMessage('CloseObs');
end;
