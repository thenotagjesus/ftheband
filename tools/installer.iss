; FtheBand per-user installer (Inno Setup 6). No admin rights needed.
; Build: ISCC.exe /DStageDir=<staged package folder> /DVersion=0.2.0-beta tools\installer.iss
; StageDir must contain FtheBand.exe, samples\, docs (see tools\package-win.ps1 layout).
#ifndef StageDir
  #define StageDir "..\dist\FtheBand-0.2.0-beta-win-x64"
#endif
#ifndef Version
  #define Version "0.2.0-beta"
#endif

[Setup]
AppId={{8F3B2A41-7C2D-4E5F-9A1B-465448454241}
AppName=FtheBand
AppVersion={#Version}
AppPublisher=Ivan Shaw with Deadalus
AppPublisherURL=https://github.com/thenotagjesus/ftheband
DefaultDirName={localappdata}\Programs\FtheBand
DefaultGroupName=FtheBand
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\dist
OutputBaseFilename=FtheBand-{#Version}-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
LicenseFile={#StageDir}\LICENSE
UninstallDisplayName=FtheBand {#Version}

[Tasks]
Name: "desktopicon"; Description: "Create a &Desktop shortcut"; GroupDescription: "Shortcuts:"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\FtheBand"; Filename: "{app}\FtheBand.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\FtheBand"; Filename: "{app}\FtheBand.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\FtheBand.exe"; Description: "Launch FtheBand now"; Flags: nowait postinstall skipifsilent
