[Setup]
AppId=twitch-second-obs-plugin
AppName=Twitch Second Stream для OBS
AppVersion=1.0
DefaultDirName={commonappdata}\obs-studio\plugins\twitch-second
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
OutputDir=installer
OutputBaseFilename=twitch-second-setup
UninstallDisplayName=Twitch Second Stream для OBS

[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"

[Files]
Source: "dist\twitch-second\twitch-second.dll"; DestDir: "{app}"; Flags: ignoreversion

[Code]
function ObsRunning(): Boolean;
var
  Code: Integer;
begin
  Result := Exec(ExpandConstant('{cmd}'), '/C tasklist /FI "IMAGENAME eq obs64.exe" | find /I "obs64.exe"',
    '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if ObsRunning() then
    Result := 'Сначала закройте OBS, затем запустите установку снова.';
end;
