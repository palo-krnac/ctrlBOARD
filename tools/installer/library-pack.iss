; Installer of a ctrlBOARD library pack for Windows (Inno Setup 6): a library
; of a manufacturer with its 3D models, kept apart from the program so the
; program stays small. CI runs it over the "pack" folder:
;   set CTRLBOARD_PACK=Wurth_Elektronik
;   set CTRLBOARD_PACK_TITLE=Würth Elektronik
;   ISCC.exe tools\installer\library-pack.iss
; The files go where ctrlBOARD looks for the user's libraries; the program
; reads them at its next start.

#define Pack GetEnv("CTRLBOARD_PACK")
#define PackTitle GetEnv("CTRLBOARD_PACK_TITLE")
#if Pack == ""
  #error CTRLBOARD_PACK is not set
#endif

[Setup]
AppId=ctrlBOARD-library-{#Pack}
AppName=ctrlBOARD library {#PackTitle}
AppVersion=1
AppVerName=ctrlBOARD library {#PackTitle}
AppPublisher=ctrlBOARD
AppPublisherURL=https://github.com/palo-krnac/ctrlBOARD
; Beside the user's own parts: %LOCALAPPDATA%\ctrl32\ctrlBOARD\libraries
DefaultDirName={localappdata}\ctrl32\ctrlBOARD\libraries\{#Pack}
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=..\..\installer-out
OutputBaseFilename=ctrlBOARD-library-{#Pack}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
; A library of one user: no administrator rights are needed.
PrivilegesRequired=lowest
; Würth's licence terms are shown before the library is installed, when the pack has them.
#if FileExists("..\..\pack\License.txt")
LicenseFile=..\..\pack\License.txt
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "slovak"; MessagesFile: "compiler:Languages\Slovak.isl"
Name: "czech"; MessagesFile: "compiler:Languages\Czech.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"

[Files]
Source: "..\..\pack\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion
