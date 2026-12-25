; Installer for LG-Flow, compiled by package.ps1, which passes:
;   AppVersion  shown version, for example 0.2.0
;   AppNumber   the same as plain numbers
;   Stage       folder with the files to install

[Setup]
; Never change the AppId: it is how a new version finds the installed one.
#ifndef AppGuid
  #define AppGuid "6C0E3C1B-6C5E-4E0B-9D0C-3F5B0C7A41D2"
#endif
AppId={{{#AppGuid}}
AppName=LG-Flow
AppVersion={#AppVersion}
AppVerName=LG-Flow {#AppVersion}
AppPublisher=LG-Flow
AppPublisherURL=https://github.com/leo-01000111/LG-FLOW
VersionInfoVersion={#AppNumber}
; For the current user, without an administrator password; the first page
; offers an installation for everyone.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
DefaultDirName={autopf}\LG-Flow
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputBaseFilename=LG-Flow-{#AppVersion}-setup
SetupIconFile=..\..\src\app\lgflow.ico
UninstallDisplayIcon={app}\lgflow_app.exe
UninstallDisplayName=LG-Flow
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes
RestartApplications=no

[Tasks]
Name: desktopicon; Description: "Create a &desktop shortcut"; Flags: unchecked

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\LG-Flow"; Filename: "{app}\lgflow_app.exe"
Name: "{autodesktop}\LG-Flow"; Filename: "{app}\lgflow_app.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\lgflow_app.exe"; Description: "Start LG-Flow"; Flags: nowait postinstall skipifsilent
; "Update now" in the app runs this installer silently with /relaunch=1.
Filename: "{app}\lgflow_app.exe"; Flags: nowait runasoriginaluser; Check: RelaunchRequested

[Code]
function RelaunchRequested: Boolean;
begin
  Result := ExpandConstant('{param:relaunch|0}') = '1';
end;
