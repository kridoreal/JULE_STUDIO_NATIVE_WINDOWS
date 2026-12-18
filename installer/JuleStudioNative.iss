#ifndef AppVersion
  #define AppVersion "0.0.1"
#endif

[Setup]
AppId={{B1E4BC4C-9C9C-4E72-9E9B-9B48173CA4D0}
AppName=JULE STUDIO Native Windows
AppVersion={#AppVersion}
AppPublisher=JULE STUDIO
DefaultDirName={localappdata}\Programs\JULE STUDIO Native
DefaultGroupName=JULE STUDIO Native
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
CloseApplications=yes
CloseApplicationsFilter=JuleStudioNative.exe
OutputDir=..\package
OutputBaseFilename=JULE-STUDIO-Native-Windows-{#AppVersion}-Setup
UninstallDisplayIcon={app}\JuleStudioNative.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
Uninstallable=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"

[Files]
Source: "..\package\app\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\JULE STUDIO Native"; Filename: "{app}\JuleStudioNative.exe"
Name: "{autodesktop}\JULE STUDIO Native"; Filename: "{app}\JuleStudioNative.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\JuleStudioNative.exe"; Description: "Launch JULE STUDIO Native"; Flags: nowait postinstall skipifsilent
