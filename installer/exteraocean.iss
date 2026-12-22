; ExteraOcean Desktop installer (Inno Setup 6), modelled on Telegram/build/setup.iss.
; ISCC /DAppVersion=7.2.9 /DReleasePath=<dir with ExteraOcean.exe and modules> /DIconFile=<icon256.ico> /O<out dir> exteraocean.iss

#define MyAppName "ExteraOcean"
#define MyAppExeName "ExteraOcean.exe"
; Must match AppId in Telegram/SourceFiles/core/version.h (patch/apply.py).
#define MyAppId "E47F6C69-786B-4925-A8E3-2245B70CBD76"

[Setup]
AppId={{{#MyAppId}}
AppName={#MyAppName}
AppVersion={#AppVersion}
AppVerName={#MyAppName} {#AppVersion}
AppPublisher={#MyAppName}
; Same folder as the app data (%APPDATA%\ExteraOcean), like Telegram Desktop.
DefaultDirName={userappdata}\{#MyAppName}
; The app looks for "<Start menu>\ExteraOcean\ExteraOcean.lnk" to know it is installed.
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
AllowNoIcons=yes
SetupIconFile={#IconFile}
UninstallDisplayName=ExteraOcean Desktop
UninstallDisplayIcon={app}\{#MyAppExeName}
OutputBaseFilename=ExteraOcean-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
DisableStartupPrompt=yes
PrivilegesRequired=lowest
VersionInfoVersion={#AppVersion}.0
CloseApplications=force
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern

[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "uk"; MessagesFile: "compiler:Languages\Ukrainian.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#ReleasePath}\{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#ReleasePath}\modules\*"; DestDir: "{app}\modules"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#ReleasePath}\python\*"; DestDir: "{app}\python"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#ReleasePath}\docs\*"; DestDir: "{app}\docs"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{userdesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: files; Name: "{app}\data"
Type: files; Name: "{app}\data_config"
Type: files; Name: "{app}\log.txt"
Type: filesandordirs; Name: "{app}\DebugLogs"
Type: filesandordirs; Name: "{app}\tdata"
Type: filesandordirs; Name: "{app}\tcache"
Type: filesandordirs; Name: "{app}\tdumps"
