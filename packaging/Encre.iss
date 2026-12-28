; Installateur d'Encre (Inno Setup 6). Compilé par packaging\build-release.ps1.
#ifndef SourceRoot
  #define SourceRoot AddBackslash(SourcePath) + ".."
#endif
#ifndef AppVersion
  #define AppVersion "1.2.0"
#endif
#ifndef ExePath
  #define ExePath SourceRoot + "\dist\Encre.exe"
#endif
#ifndef OutputDir
  #define OutputDir SourceRoot + "\dist"
#endif

[Setup]
AppId={{8E9F9888-C02D-479A-81D3-39C0BA4F00C3}
AppName=Encre
AppVersion={#AppVersion}
AppVerName=Encre {#AppVersion}
AppPublisher=Encre contributors
AppPublisherURL=https://github.com/Masafir/Encre
AppSupportURL=https://github.com/Masafir/Encre/issues
AppUpdatesURL=https://github.com/Masafir/Encre/releases
AppCopyright=Copyright (c) 2026 Encre contributors - MIT
DefaultDirName={localappdata}\Programs\Encre
DefaultGroupName=Encre
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible and not arm64
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename=Encre-{#AppVersion}-Setup
SetupIconFile={#SourceRoot}\assets\encre.ico
UninstallDisplayIcon={app}\Encre.exe
LicenseFile={#SourceRoot}\LICENSE
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
VersionInfoVersion={#AppVersion}.0
VersionInfoDescription=Encre - Installation pour le compte utilisateur
CloseApplications=yes
RestartApplications=no
SetupMutex=Local\Encre.Setup
DisableProgramGroupPage=yes
DisableWelcomePage=no
UninstallDisplayName=Encre
ChangesAssociations=yes

[Languages]
Name: "french"; MessagesFile: "compiler:Languages\French.isl"

[Tasks]
Name: "openwith"; Description: "Proposer Encre dans « Ouvrir avec » et le clic droit des PDF"
Name: "desktopicon"; Description: "Créer un raccourci sur le bureau"; Flags: unchecked

[Files]
Source: "{#ExePath}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceRoot}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceRoot}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{userprograms}\Encre"; Filename: "{app}\Encre.exe"
Name: "{userdesktop}\Encre"; Filename: "{app}\Encre.exe"; Tasks: desktopicon; Check: Fresh

[Registry]
; Date de la dernière recherche de mise à jour, écrite par l'application.
Root: HKCU; Subkey: "Software\Masafir"; Flags: dontcreatekey uninsdeletekeyifempty
Root: HKCU; Subkey: "Software\Masafir\Updates"; Flags: dontcreatekey uninsdeletekeyifempty
Root: HKCU; Subkey: "Software\Masafir\Updates\Encre"; Flags: dontcreatekey uninsdeletekey
; Type de fichier « Document PDF (Encre) », proposé dans « Ouvrir avec » sans remplacer le lecteur PDF par défaut.
Root: HKCU; Subkey: "Software\Classes\Encre.PDF"; ValueType: string; ValueData: "Document PDF"; Tasks: openwith; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\Encre.PDF\DefaultIcon"; ValueType: string; ValueData: """{app}\Encre.exe"",0"; Tasks: openwith
Root: HKCU; Subkey: "Software\Classes\Encre.PDF\shell\open\command"; ValueType: string; ValueData: """{app}\Encre.exe"" ""%1"""; Tasks: openwith
Root: HKCU; Subkey: "Software\Classes\.pdf\OpenWithProgids"; ValueType: string; ValueName: "Encre.PDF"; ValueData: ""; Tasks: openwith; Flags: uninsdeletevalue
Root: HKCU; Subkey: "Software\Classes\Applications\Encre.exe"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "Encre"; Tasks: openwith; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\Applications\Encre.exe\SupportedTypes"; ValueType: string; ValueName: ".pdf"; ValueData: ""; Tasks: openwith
Root: HKCU; Subkey: "Software\Classes\Applications\Encre.exe\shell\open\command"; ValueType: string; ValueData: """{app}\Encre.exe"" ""%1"""; Tasks: openwith
; Clic droit sur un PDF : « Remplir avec Encre ».
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.pdf\shell\Encre"; ValueType: string; ValueData: "Remplir avec Encre"; Tasks: openwith; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.pdf\shell\Encre"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\Encre.exe"",0"; Tasks: openwith
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.pdf\shell\Encre\command"; ValueType: string; ValueData: """{app}\Encre.exe"" ""%1"""; Tasks: openwith

[Run]
Filename: "{app}\Encre.exe"; Description: "Lancer Encre"; Flags: nowait postinstall skipifsilent
Filename: "{app}\Encre.exe"; Flags: nowait skipifnotsilent; Check: Updating

[Code]
// Mise à jour lancée depuis l'application : elle se rouvre ensuite, et les choix faits depuis (raccourci, démarrage) sont gardés.
function Updating(): Boolean;
begin
  Result := ExpandConstant('{param:relaunch|0}') = '1';
end;

function Fresh(): Boolean;
begin
  Result := not Updating();
end;
