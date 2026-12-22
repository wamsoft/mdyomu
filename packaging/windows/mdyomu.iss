; mdyomu の Windows インストーラ（Inno Setup 6）
;
; tools/package.py が組み立てたフォルダから作る（ふつうは package.py が呼ぶ）:
;   iscc /DAppVersion=0.1.0 /DSourceDir=<配布物のフォルダ> /DOutputDir=<出力先> [/DHasLicense=1] packaging/windows/mdyomu.iss
;
; - 既定はユーザーごとのインストール（管理者権限が要らない。%LOCALAPPDATA%\Programs\mdyomu）。
;   ダイアログか /ALLUSERS ですべてのユーザー（Program Files）にも入れられる
; - スタートメニューの項目、任意でデスクトップのアイコン、任意で .md の「プログラムから開く」への登録
;   （既定のアプリは奪わない。OpenWithProgids に足すだけ）
; - 署名するときは /DSignWith=<名前> と /S<名前>=<コマンド> を足す（package.py --sign）。インストーラと、
;   入れた先に置くアンインストーラに署名が付く。中身の exe は固める前に署名しておく
; - アンインストールしても設定（%APPDATA%\wamsoft\mdyomu）は残す

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #error SourceDir を /DSourceDir=... で渡す
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

[Setup]
AppId={{B5E266AF-6288-47E4-8373-DC0266C6BF4B}
AppName=mdyomu
AppVersion={#AppVersion}
AppVerName=mdyomu {#AppVersion}
AppPublisher=wamsoft
AppPublisherURL=https://github.com/wamsoft/mdyomu
DefaultDirName={autopf}\mdyomu
DefaultGroupName=mdyomu
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=mdyomu-{#AppVersion}-windows-x64-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\mdyomu.exe
SetupIconFile=..\icon\mdyomu.ico
#ifdef HasLicense
LicenseFile={#SourceDir}\licenses\LICENSE-mdyomu.txt
#endif
ChangesAssociations=yes
SetupLogging=yes
#ifdef SignWith
SignTool={#SignWith}
SignedUninstaller=yes
; やり直しは tools/sign_windows.py がする
SignToolRetryCount=0
#endif

[Languages]
Name: "ja"; MessagesFile: "compiler:Languages\Japanese.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
ja.AssocMd=.md ファイルの「プログラムから開く」に mdyomu を加える
en.AssocMd=Add mdyomu to "Open with" for .md files
ja.MdDoc=Markdown 文書
en.MdDoc=Markdown document

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "assocmd"; Description: "{cm:AssocMd}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
; portable.txt は配置版だけのもの（インストール版は設定を %APPDATA% に置く）
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "portable.txt,settings"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\mdyomu"; Filename: "{app}\mdyomu.exe"
Name: "{autodesktop}\mdyomu"; Filename: "{app}\mdyomu.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\mdyomu.md"; ValueType: string; ValueName: ""; ValueData: "{cm:MdDoc}"; Flags: uninsdeletekey; Tasks: assocmd
Root: HKA; Subkey: "Software\Classes\mdyomu.md\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\mdyomu.exe,0"; Tasks: assocmd
Root: HKA; Subkey: "Software\Classes\mdyomu.md\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\mdyomu.exe"" ""%1"""; Tasks: assocmd
Root: HKA; Subkey: "Software\Classes\.md\OpenWithProgids"; ValueType: string; ValueName: "mdyomu.md"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assocmd
Root: HKA; Subkey: "Software\Classes\.markdown\OpenWithProgids"; ValueType: string; ValueName: "mdyomu.md"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assocmd
Root: HKA; Subkey: "Software\Classes\Applications\mdyomu.exe"; Flags: uninsdeletekey; Tasks: assocmd
Root: HKA; Subkey: "Software\Classes\Applications\mdyomu.exe\SupportedTypes"; ValueType: string; ValueName: ".md"; ValueData: ""; Tasks: assocmd
Root: HKA; Subkey: "Software\Classes\Applications\mdyomu.exe\SupportedTypes"; ValueType: string; ValueName: ".markdown"; ValueData: ""; Tasks: assocmd

[Run]
Filename: "{app}\mdyomu.exe"; Description: "{cm:LaunchProgram,mdyomu}"; Flags: nowait postinstall skipifsilent
