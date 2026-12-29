; Build with scripts/build-windows-installer.py after Windows deployment.
[Setup]
AppId=io.github.birdie-github.NotQuiteRSS
AppName={#Product}
AppVersion={#Release}
VersionInfoVersion={#NumericRelease}.0
VersionInfoTextVersion={#Release}
VersionInfoProductTextVersion={#Release}
OutputBaseFilename={#Product}-{#Release}-Windows-x86_64
SetupIconFile=..\..\resources\external\icons\application.ico
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
UsePreviousPrivileges=no
DefaultDirName={code:DefaultFolder}
DisableDirPage=no
DisableProgramGroupPage=yes
Uninstallable=IsAdminInstallMode
CreateUninstallRegKey=IsAdminInstallMode
UninstallDisplayIcon={app}\{#AppExe}
SetupMutex=Global\NotQuiteRSSSetup
CloseApplications=no
RestartApplications=no
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Messages]
PrivilegesRequiredOverrideInstruction=Choose how to install {#Product}
PrivilegesRequiredOverrideText1=Normal installation keeps your data in your Windows profile and requires administrator rights. Portable installation keeps your data in the chosen folder.
PrivilegesRequiredOverrideAllUsersRecommended=&Normal installation (all users)
PrivilegesRequiredOverrideCurrentUser=&Portable installation

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked; Check: IsAdminInstallMode

[Files]
Source: "{#Meta}\install.manifest"; Flags: dontcopy
Source: "{#Meta}\{#Marker}"; DestDir: "{app}"; Flags: onlyifdoesntexist; Check: not IsAdminInstallMode
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{commonprograms}\{#Product}"; Filename: "{app}\{#AppExe}"; Check: IsAdminInstallMode
Name: "{commondesktop}\{#Product}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon; Check: IsAdminInstallMode

[UninstallDelete]
Type: files; Name: "{app}\install.manifest"
Type: files; Name: "{app}\install.manifest.new"
Type: dirifempty; Name: "{app}"

[Code]
#include "upgrade.iss"
