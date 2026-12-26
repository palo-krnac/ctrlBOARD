; Installer of a ctrlEDA library pack for Windows (Inno Setup 6): a library
; of a manufacturer with its 3D models, kept apart from the program so the
; program stays small. CI runs it over the "pack" folder:
;   set CTRLEDA_PACK=Wurth_Elektronik
;   set CTRLEDA_PACK_TITLE=Würth Elektronik
;   ISCC.exe tools\installer\library-pack.iss
; The files go where ctrlEDA looks for the user's libraries; the program
; reads them at its next start.

#define Pack GetEnv("CTRLEDA_PACK")
#define PackTitle GetEnv("CTRLEDA_PACK_TITLE")
#if Pack == ""
  #error CTRLEDA_PACK is not set
#endif

[Setup]
AppId=ctrlEDA-library-{#Pack}
AppName=ctrlEDA library {#PackTitle}
AppVersion=1
AppVerName=ctrlEDA library {#PackTitle}
AppPublisher=ctrlEDA
AppPublisherURL=https://github.com/ctrlEDA/ctrlEDA
; Beside the user's own parts: %LOCALAPPDATA%\ctrl32\ctrlEDA\libraries
DefaultDirName={localappdata}\ctrl32\ctrlEDA\libraries\{#Pack}
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=..\..\installer-out
OutputBaseFilename=ctrlEDA-library-{#Pack}-setup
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
