; Instalator ISO GrowingPlayer (Inno Setup 6). Budowany przez scripts\installer.ps1 z gotowej paczki dist\IsoGrowingPlayer.
; Wersja jest podawana z zewnatrz: ISCC /DAppVersion=0.1 installer\IsoGrowingPlayer.iss
; Instalacja nie wymaga uprawnien administratora (domyslnie dla biezacego uzytkownika); mozna wybrac "dla wszystkich".

#ifndef AppVersion
  #define AppVersion "0.0"
#endif

[Setup]
AppId={{B3A7D9E4-1C52-4F0B-8E6A-72D4C91F5A28}
AppName=ISO GrowingPlayer
AppVersion={#AppVersion}
AppVerName=ISO GrowingPlayer {#AppVersion}
AppPublisher=Studio Krause
AppPublisherURL=https://github.com/studiokrause/iso-growingplayer
AppSupportURL=https://github.com/studiokrause/iso-growingplayer
DefaultDirName={autopf}\ISO GrowingPlayer
DefaultGroupName=ISO GrowingPlayer
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.18362
OutputDir=..\dist
OutputBaseFilename=IsoGrowingPlayer-{#AppVersion}-setup
SetupIconFile=..\res\icon.ico
UninstallDisplayIcon={app}\IsoGrowingPlayer.exe
UninstallDisplayName=ISO GrowingPlayer {#AppVersion}
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
WizardStyle=modern
CloseApplications=yes
VersionInfoVersion={#AppVersion}.0.0
VersionInfoProductName=ISO GrowingPlayer
VersionInfoCompany=Studio Krause

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "pl"; MessagesFile: "compiler:Languages\Polish.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "..\dist\IsoGrowingPlayer\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
; do 0.3 w paczce byl nieuzywany instalator Visual C++
Type: files; Name: "{app}\vc_redist.x64.exe"

[Icons]
Name: "{autoprograms}\ISO GrowingPlayer"; Filename: "{app}\IsoGrowingPlayer.exe"
Name: "{autodesktop}\ISO GrowingPlayer"; Filename: "{app}\IsoGrowingPlayer.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\IsoGrowingPlayer.exe"; Description: "{cm:LaunchProgram,ISO GrowingPlayer}"; Flags: nowait postinstall skipifsilent
