; XCap 可选安装包（T4.6b）：有 Inno Setup 6 时编译，无则跳过
; 编译：iscc installer\xcap.iss   →  artifacts\XCap-0.1.0-setup.exe
#define MyAppName "XCap"
#define MyAppVersion "0.1.0"
#define MyAppPublisher "XCap"

[Setup]
AppId={{6B9E2E31-6F38-4C2A-9A6B-9C2B5B7A1E01}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\XCap
DefaultGroupName=XCap
DisableProgramGroupPage=yes
OutputDir=..\artifacts
OutputBaseFilename=XCap-{#MyAppVersion}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SetupIconFile=..\res\xcap.ico
UninstallDisplayIcon={app}\XCap.exe

[Files]
Source: "..\build\bin\XCap.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\XCap"; Filename: "{app}\XCap.exe"
Name: "{group}\卸载 XCap"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\XCap.exe"; Description: "运行 XCap"; Flags: nowait postinstall skipifsilent
