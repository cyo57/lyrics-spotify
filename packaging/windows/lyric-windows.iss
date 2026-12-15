; Inno Setup 6 script for the Windows installer.
; Build with ISCC.exe /DAppVersion=<version> /DStageDir=<windeployqt stage>
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef StageDir
  #define StageDir "..\..\dist\lyric-windows-" + AppVersion + "-win64"
#endif

[Setup]
AppId={{8F1B2E7A-4C5D-4E8B-9A3F-1D2C6B7E9F40}
AppName=Lyric Windows
AppVersion={#AppVersion}
AppVerName=Lyric Windows {#AppVersion}
AppPublisher=cyo57
AppPublisherURL=https://github.com/cyo57/lyrics-spotify
AppSupportURL=https://github.com/cyo57/lyrics-spotify/issues
AppUpdatesURL=https://github.com/cyo57/lyrics-spotify/releases
DefaultDirName={autopf}\Lyric Windows
DefaultGroupName=Lyric Windows
DisableProgramGroupPage=yes
OutputDir=..\..\dist
OutputBaseFilename=lyric-windows-{#AppVersion}-setup
SetupIconFile=..\..\resources\lyric-linux.ico
UninstallDisplayIcon={app}\lyric-windows.exe
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
CloseApplications=yes
RestartApplications=no
LicenseFile=..\..\LICENSE
InfoBeforeFile=install-notes.txt

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Lyric Windows"; Filename: "{app}\lyric-windows.exe"
Name: "{group}\Lyric Windows (Desktop Lyrics)"; Filename: "{app}\lyric-windows.exe"; Parameters: "--overlay"
Name: "{group}\Uninstall Lyric Windows"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Lyric Windows"; Filename: "{app}\lyric-windows.exe"; Parameters: "--overlay"; Tasks: desktopicon

[Run]
Filename: "{app}\lyric-windows.exe"; Parameters: "--overlay"; Description: "Launch Lyric Windows with desktop lyrics"; Flags: nowait postinstall skipifsilent
