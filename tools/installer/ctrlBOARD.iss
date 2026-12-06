; Installer of ctrlBOARD for Windows (Inno Setup 6). CI runs it over the "dist"
; folder that holds the program with Qt and the Visual C++ runtime:
;   set CTRLBOARD_VERSION=0.1.0
;   ISCC.exe tools\installer\ctrlBOARD.iss
; The result is installer-out\ctrlBOARD-<version>-windows-x64-setup.exe.

#define AppVersion GetEnv("CTRLBOARD_VERSION")
#if AppVersion == ""
  #define AppVersion "0.0.0"
#endif

[Setup]
; The same AppId in every version, so a newer installer replaces the older program.
AppId={{B1D0A7C3-5E2F-4A68-9B1C-7F3E2D4C8A50}
AppName=ctrlBOARD
AppVersion={#AppVersion}
AppVerName=ctrlBOARD {#AppVersion}
AppPublisher=ctrlBOARD
AppPublisherURL=https://github.com/palo-krnac/ctrlBOARD
DefaultDirName={autopf}\ctrlBOARD
DefaultGroupName=ctrlBOARD
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\ctrlBOARD.exe
OutputDir=..\..\installer-out
OutputBaseFilename=ctrlBOARD-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Installs for one user without administrator rights, or for everybody when asked.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "slovak"; MessagesFile: "compiler:Languages\Slovak.isl"
Name: "czech"; MessagesFile: "compiler:Languages\Czech.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
Name: "hungarian"; MessagesFile: "compiler:Languages\Hungarian.isl"
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "polish"; MessagesFile: "compiler:Languages\Polish.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "..\..\dist\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\ctrlBOARD"; Filename: "{app}\ctrlBOARD.exe"
Name: "{autodesktop}\ctrlBOARD"; Filename: "{app}\ctrlBOARD.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\ctrlBOARD.exe"; Description: "{cm:LaunchProgram,ctrlBOARD}"; Flags: nowait postinstall skipifsilent
