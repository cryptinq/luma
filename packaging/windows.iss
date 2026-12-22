; Inno Setup: iscc /DVersion=0.5.0 /DBuild=<artefacts> /DOut=<folder> windows.iss
[Setup]
AppId={{7C1B1C7E-6D0B-4B8E-9B0C-5C0F4E5A7A11}
AppName=Houle
AppVersion={#Version}
AppPublisher=Houle
DefaultDirName={autopf}\Houle
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile=..\LICENSE
OutputDir={#Out}
OutputBaseFilename=Houle-{#Version}-Windows
Compression=lzma2
SolidCompression=yes
UninstallDisplayName=Houle

[Components]
Name: "vst3"; Description: "VST3 plug-in"; Types: full compact custom; Flags: checkablealone
Name: "app"; Description: "Standalone application"; Types: full

[InstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Houle.vst3"

[Files]
Source: "{#Build}\VST3\Houle.vst3\*"; DestDir: "{commoncf64}\VST3\Houle.vst3"; Flags: recursesubdirs ignoreversion; Components: vst3
Source: "{#Build}\Standalone\Houle.exe"; DestDir: "{app}"; Flags: ignoreversion; Components: app
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "License.txt"

[Icons]
Name: "{autoprograms}\Houle"; Filename: "{app}\Houle.exe"; Components: app
