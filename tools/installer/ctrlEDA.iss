; Installer of ctrlEDA for Windows (Inno Setup 6). CI runs it over the "dist"
; folder that holds the program with Qt and the Visual C++ runtime:
;   set CTRLEDA_VERSION=0.4.1
;   ISCC.exe tools\installer\ctrlEDA.iss
; The result is installer-out\ctrlEDA-<version>-windows-x64-setup.exe.

#define AppVersion GetEnv("CTRLEDA_VERSION")
#if AppVersion == ""
  #define AppVersion "0.0.0"
#endif

[Setup]
; The same AppId in every version, so a newer installer replaces the older program.
AppId={{B1D0A7C3-5E2F-4A68-9B1C-7F3E2D4C8A50}
AppName=ctrlEDA
AppVersion={#AppVersion}
AppVerName=ctrlEDA {#AppVersion}
AppPublisher=ctrlEDA
AppPublisherURL=https://github.com/ctrlEDA/ctrlEDA
DefaultDirName={autopf}\ctrlEDA
DefaultGroupName=ctrlEDA
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\ctrlEDA.exe
OutputDir=..\..\installer-out
OutputBaseFilename=ctrlEDA-{#AppVersion}-windows-x64-setup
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

; Up to 0.8.0 the program was called ctrlBOARD: what would be left of it.
[InstallDelete]
; Libraries that are called otherwise now would stay beside the new ones. The user's own are not here.
Type: filesandordirs; Name: "{app}\libraries\ctrlLIBRARY"
Type: filesandordirs; Name: "{app}\libraries\Enclosures"
Type: files; Name: "{app}\ctrlBOARD.exe"
Type: files; Name: "{app}\ctrlboard-cli.exe"
Type: files; Name: "{autoprograms}\ctrlBOARD.lnk"
Type: files; Name: "{autodesktop}\ctrlBOARD.lnk"

[Icons]
Name: "{autoprograms}\ctrlEDA"; Filename: "{app}\ctrlEDA.exe"
Name: "{autodesktop}\ctrlEDA"; Filename: "{app}\ctrlEDA.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\ctrlEDA.exe"; Description: "{cm:LaunchProgram,ctrlEDA}"; Flags: nowait postinstall skipifsilent
