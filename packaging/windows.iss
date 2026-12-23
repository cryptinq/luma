; Inno Setup, called by tools/package.py: iscc /DName=... /DCompany=... /DVersion=0.5.0 /DBuild=<artefacts> /DOut=<folder> windows.iss
[Setup]
AppId={{7C1B1C7E-6D0B-4B8E-9B0C-5C0F4E5A7A11}
AppName={#Name}
AppVersion={#Version}
AppPublisher={#Company}
DefaultDirName={autopf}\{#Name}
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile=..\LICENSE
OutputDir={#Out}
OutputBaseFilename={#Name}-{#Version}-Windows
Compression=lzma2
SolidCompression=yes
UninstallDisplayName={#Name}

[Components]
Name: "vst3"; Description: "VST3 plug-in"; Types: full compact custom; Flags: checkablealone
Name: "app"; Description: "Standalone application"; Types: full

[InstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\{#Name}.vst3"; Components: vst3

[Files]
Source: "{#Build}\VST3\{#Name}.vst3\*"; DestDir: "{commoncf64}\VST3\{#Name}.vst3"; Flags: recursesubdirs ignoreversion; Components: vst3
Source: "{#Build}\Standalone\{#Name}.exe"; DestDir: "{app}"; Flags: ignoreversion; Components: app
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "License.txt"
Source: "..\tools\factory\LICENSE.txt"; DestDir: "{app}"; DestName: "License of the content.txt"
Source: "..\THIRD_PARTY.md"; DestDir: "{app}"; DestName: "Third-party licenses.md"
Source: "..\docs\GUIDE.md"; DestDir: "{app}"; DestName: "Guide.md"
Source: "..\README.fr.md"; DestDir: "{app}"; DestName: "Lisez-moi.md"
Source: "..\CHANGELOG.md"; DestDir: "{app}"; DestName: "Changes.md"

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Name}.exe"; Components: app
