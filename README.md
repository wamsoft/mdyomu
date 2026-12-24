# mdyomu

Markdown を日本語の組版で読むための、デスクトップ用のビューワーです（Windows / macOS / Linux）。

ブラウザの代わりに、組版ライブラリ [jtypeset](https://github.com/wamsoft/jtypeset) で本文を組みます。約物の詰め・禁則・
両端揃えといった日本語の組版（JLReq 水準）がかかった状態で読めます。縦書きの文書は横へ送って読め、ページ表示に
切り替えると、段組・見開きでも読めます。数式（LaTeX）と mermaid の図もそのまま組みます。小説などのテキストファイル（.txt）も、
ルビ・傍点・青空文庫の注記を読んで縦書きで組みます。見ているままの体裁で PDF にも書き出せます。CSV / TSV は表で見られます。

![連続表示（横書き）](docs/images/scroll.png)

## 入手とインストール

GitHub の Releases から、OS に合った配布物を取ってください。どの OS にも、展開して置くだけの**配置版**と**インストーラ版**があります。

| OS | 配置版（展開して置くだけ） | インストーラ版 |
|---|---|---|
| Windows（x64） | `mdyomu-<版>-windows-x64.zip` | `mdyomu-<版>-windows-x64-setup.exe` |
| macOS（x64 / arm64） | `mdyomu-<版>-macos-<arch>.zip`（mdyomu.app） | `mdyomu-<版>-macos-<arch>.dmg` |
| Linux（x64） | `mdyomu-<版>-linux-x64.tar.gz` | `mdyomu_<版>_amd64.deb` |

- **Windows**: 配置版は zip を展開して `mdyomu.exe` を起動します。インストーラ版は、ユーザーごと（管理者なら全員にも）に入ります。
  .md の「プログラムから開く」にも加えられます（既定のアプリは変えません）。0.2.0 より後の版には
  `WAMSOFT LTD. PARTNERSHIP` の署名が付きます（0.2.0 までは署名がありません）。署名があっても、出たばかりの版では
  SmartScreen が確認を出すことがあります。そのときは発行元を確かめて「詳細情報」→「実行」で起動してください
- **macOS**: `mdyomu.app` を「アプリケーション」に置きます（.dmg なら開いて落とします）。公証はまだしていないので、
  初回は右クリック →「開く」で起動してください
- **Linux**: 配置版は tar.gz を展開して `mdyomu` を起動します。.deb は `sudo apt install ./mdyomu_<版>_amd64.deb` で入ります
  （`/opt/mdyomu` に置き、`/usr/bin/mdyomu` とメニューの項目ができます）。glibc 2.29 以降（Debian 10 / Ubuntu 20.04 以降）で動きます

設定（最近使ったもの・表示の設定）は、インストーラ版と macOS では OS の決まった場所（Windows は `%APPDATA%\wamsoft\mdyomu`）に、
配置版（Windows / Linux）では実行ファイルと同じフォルダの `settings/` に置きます。

## 使い方

1. 起動して、上の帯の「開く」（Ctrl+O）で Markdown・テキスト・CSV のファイルを選びます。ファイルやフォルダを窓に落としても開けます
2. 左の欄の「目次」で見出しへ飛び、「ファイル」で同じフォルダの別の文書に移ります（「フォルダを開く」でフォルダを選ぶと、
   中の Markdown が木で並びます）
3. 文字の大きさは ＋ / −（Ctrl+ホイール）で変えます。窓の幅に合わせて組み直すかは「リフロー」で切り替えます
4. 段組で読みたいとき、印刷の体裁を見たいときは「ページ」でページ表示にします。縦置きの判型なら「見開き」もできます
5. 上の帯の左の「PDF」で左に PDF の欄を出し、本文と版面（判型・段組・余白・柱・ノンブル）を選びながらページで見て、
   「PDF に保存…」で書き出します
6. 書字方向・書体・文字の大きさなどは「設定」（Ctrl+,）で決めます。連続表示とページ表示で別に選べます

開いている文書のファイルが書き換わると、自動で読み直します（見ている所はそのままです）。エディタで書きながら横で見る、
という使い方ができます。機能と操作の説明は、アプリの中の使い方（**F1**、上の帯の「ヘルプ」）にあります。同じものが
[data/manual.ja.md](data/manual.ja.md)（英語版 [data/manual.en.md](data/manual.en.md)）です。

コマンドラインからも開けます。

```bash
mdyomu README.md                       # ファイルを開く
mdyomu docs/                           # フォルダを開く（左の欄に一覧）
mdyomu docs/index.json                 # インデックスを開く（書いた順番とグループで一覧。下の「インデックス」）
mdyomu --page --spread novel.md        # ページ表示・見開きで開く
mdyomu --export-pdf out.pdf report.md  # 窓を出さずに PDF に書き出す（--set writing=vertical なども効く）
```

> **Windows でスクリプトから使うとき**: Windows 版の mdyomu は窓のアプリ（GUI サブシステム）なので、PowerShell や、
> 打ち込んで使う cmd は、終わるのを待たずに次へ進みます。出力は画面に出ますが、`$v = mdyomu --version` や `> file` では
> 受け取れず、終了コード（`$LASTEXITCODE`）も入りません。終わるのを待って結果を使うときは、パイプに通してください。
>
> ```powershell
> mdyomu --export-pdf out.pdf report.md | Out-Null   # 終わるまで待つ。$LASTEXITCODE も入る
> $v = mdyomu --version | Out-String                  # 出力を受け取る
> ```
>
> cmd では `start "" /wait mdyomu …` で待ちます（バッチファイルの中では、そのままでも待ちます）。macOS・Linux 版は普通のコマンドと同じです。

<details>
<summary>コマンドラインのオプション</summary>

| オプション | 内容 |
|---|---|
| `--set KEY=VALUE` | 設定を 1 つ上書きする（front matter と同じキー。複数可） |
| `--zoom Z` | 拡大率（1 = 96dpi 相当） |
| `--fixed` | 窓の幅で組み直さない（設定の幅で組んで画として拡大する） |
| `--no-dpi-scale` | OS の表示の倍率（200% など）を使わない。Windows・X11 では 1 論理 px を 1 画素で出す（高解像度の画面では小さく出る）。macOS・Wayland は倍率を画素密度として持つので変わらない |
| `--scale N` | 表示の倍率を N × 画素密度にする（100% の画面で高解像度の表示を試す。macOS・Wayland の高解像度の画面では画素密度が掛かる） |
| `--find TEXT` | 検索して当たりを強調する |
| `--lang LANG` | UI の言語: `auto` / `ja` / `en` |
| `--theme THEME` | 配色: `light` / `sepia` / `dark` |
| `--page` | ページ表示で開く |
| `--spread` / `--spread-pair` | 見開きにする（1 ページ目を単独にする / 1 ページ目から組にする） |
| `--export-pdf PDF` | 窓を出さずに PDF に書き出して終わる |
| `--notes MODE` | 脚注の置き方: `end`（文末注。既定）/ `section`（節末注）/ `none` |
| `--snapshot PNG` / `--view WxH` / `--scroll PT` | 窓を出さずに 1 画面を PNG にする（大きさと表示位置） |
| `--panel pdf` / `--panel help` | PDF の欄か使い方を出して始める |
| `--setting KEY=VALUE` / `--settings-tab TAB` | `--snapshot` で設定を 1 つ変える（保存しない。複数可）/ 設定のダイアログをそのタブで出す |

</details>

## 画面

| | |
|---|---|
| ![ページ表示・縦書きの見開き](docs/images/vertical-spread.png) | ![PDF の書き出し](docs/images/pdf-panel.png) |
| ページ表示・縦書きの見開き（右から左へ） | PDF の書き出し（左の欄で版面を選びながら見る） |
| ![テキストファイルの縦書き](docs/images/text-vertical.png) | ![mermaid の図](docs/images/mermaid.png) |
| テキストファイル（Shift_JIS・青空文庫の注記）の縦書き | mermaid の図（flowchart・sequence など） |
| ![暗い配色と検索](docs/images/dark-find.png) | ![連続表示](docs/images/scroll.png) |
| 暗い配色と検索（当たりの一覧も出せる） | 連続表示（窓の幅で組み直す） |

## 機能

**組版**（jtypeset）

- 約物の詰め・禁則・追い込み／追い出し・ぶら下げ・両端揃え。欧文は front matter でハイフネーションのパターンを指定できます
- 見出しの自動採番、目次、図表番号と相互参照、脚注（文末注・節末注）
- 表（列幅の自動配分・colspan / rowspan）、コードブロックの色付け、画像（PNG / JPEG / BMP）
- LaTeX 数式（MicroTeX。数式フォントで組む）、mermaid の図（flowchart / sequence / pie / state / class / er / gantt）
- ルビ・縦中横・圏点などの記法（[jtypeset の Markdown の手引き](https://wamsoft.github.io/jtypeset/markdown/) と同じ）。
  front matter で判型・書字方向・段数・書体などを文書ごとに決められます

**テキストファイル（.txt）**

- ルビ（`｜親文字《るび》`・`漢字《かんじ》`）・傍点（`《《傍点》》`）・青空文庫の注記（傍点・傍線・太字・見出し・改ページ・
  字下げ・地付きなど）を読みます。記法は [jtypeset のテキストの記法](https://wamsoft.github.io/jtypeset/text-notation/) と同じです
- 文字コードは自動で判定します（UTF-8・UTF-16・Shift_JIS）。判定したものは題名の横に出て、設定で文書ごとに選び直せます
- 既定は縦書きです。帯の「横書き」で横書き、「プレーン」で記法を読まずにそのまま表示します。連続表示とページ表示のどちらでも読めます。
  テキストの設定は Markdown の設定とは別に覚えます

**表（.csv / .tsv）**

- 1 行目を見出しにして上に留め、表で見せます。1 行目も中身なら、表の右上の「1 行目: 見出し」を押して切り替えます
- 列の幅は中身に合わせます。長い文章の列は折り返し、それでも入らなければ横へスクロールします。数だけの列は右に揃えます
- 上の欄（Ctrl+F）に文字を打つと、その文字を含む行だけになります（英字の大文字と小文字は区別しません）
- 行を押すと選び、Shift+クリックや Shift+↑↓ で広げます。Ctrl+C でタブ区切りで写り、表計算ソフトに貼れます
- 文字コードはテキストと同じく自動で判定し、設定の「テキスト」のタブで選び直せます
- 見るだけです。編集・並べ替え・PDF への書き出しはできません

**表示**

- 連続表示: ページに分けずに、窓の幅で組み直して流します（リフロー）。決まった幅で組んで画として拡大することもできます。
  縦書きの文書は右から左へ並べ、窓の高さで組み直して横へ送ります（ホイールの下・← で読み進めます）
- ページ表示: 判型のページを縦に並べます（縦書きは右から左へ並べて横へ送ります）。段組の文書もこのまま読めます。縦置きの判型なら見開きにできます
  （見開きは縦に並べ、縦書きは右から左。1 ページ目を単独にするか、1 ページ目から組にするかを選べます）
- 本文の右端と下端にスクロールバー（縦書きは下端で、右が始め）。つまみを引くか、溝を押すと 1 画面ずつ送ります
- 拡大縮小、配色（明るい・セピア・暗い）、文字の大きさ・行の高さ・本文の書体の設定。UI は日本語と英語
- 設定（Ctrl+,）は「表示」「ページ」「テキスト（.txt）」「システム」のタブに分かれています。本文の書字方向・書体・大きさ・行の高さは
  連続表示とページ表示で別に選べます。ページ表示と PDF の判型・段組・余白・柱・ノンブル、テキストの縦中横・略語の正立・引用符、
  OS の拡大率に合わせるかなど、kakupad のビューワーと同じことを選べます

**読む**

- 左の欄に目次（今いる見出しを強調）と、フォルダの中の Markdown・テキスト・CSV の木（フォルダが無ければ最近使ったもの）
- 文書内リンクで飛び、戻る・進むもできます。相対パスの Markdown・テキスト・CSV へのリンクはアプリの中で開きます
- ドラッグで選択して写す（表はタブ区切りで写る）、全選択
- 検索（日本語は IME で入力。カーソルの移動・範囲選択・貼り付け・元に戻すもできます。大文字小文字の区別、当たりの一覧）
- ファイルが書き換わったら自動で読み直します
- PDF の書き出し: 左の欄で本文（書字方向・書体・大きさ・行の高さ）と版面（判型・段組・余白・柱・ノンブル）を選び、
  組み上がりをページで見ながら書き出します。選んだものは設定の「ページ」のタブと同じです
- 使い方（F1）をアプリの中で読めます（日本語と英語）

## 操作

| 操作 | キー・マウス |
|---|---|
| スクロール | ホイール、↑↓、PageUp / PageDown（Space）、Home / End。縦書きの連続表示は ←→ で送り（← が先）、↑↓ は縦 |
| 拡大・縮小 | Ctrl+ホイール（Mac は ⌘ も）、＋ / −、0 か拡大率を押すと 100% |
| リフローの切り替え | M、上の帯の「リフロー」 |
| 開く | Ctrl+O、ファイルを窓に落とす |
| フォルダを開く | Ctrl+Shift+O、左の欄の「フォルダを開く」、フォルダを窓に落とす |
| 左の欄の出し入れ | Ctrl+B、上の帯の ☰ |
| リンク | クリック（文書内は飛ぶ）。戻るは Backspace / Alt+←、進むは Alt+→ |
| 選択・写す | ドラッグ、Ctrl+C、Ctrl+A で全選択 |
| 検索 | Ctrl+F、上の帯の「検索」。Enter / F3 で次、Shift+Enter で前、Esc で閉じる。表では行の絞り込みで、Esc で全部の行に戻す |
| 読み直す | F5 / Ctrl+R |
| ページ表示・見開き | 上の帯の「ページ」「見開き」 |
| PDF に書き出す | 上の帯の左の「PDF」。左の欄で本文と版面を選びながらページで見て、「PDF に保存…」 |
| ヘルプ | F1、上の帯の「ヘルプ」（使い方。もう一度押すか Esc で戻る） |
| 設定 | Ctrl+,、上の帯の「設定」 |
| 終わる | Ctrl+Q |

## インデックス

フォルダの代わりに、文書を並べた JSON（インデックス）を開くと、左の欄の「ファイル」に、書いた順番・グループ・表示名で並びます。
読む順番を決めたいときや、読む人ごとに入口を分けたいときに使います。コマンドラインで渡すほか、「開く」で選んでも、窓に落としても開けます。

```jsonc
{
  "title": "ドキュメント",                       // 左の欄に出す名前（無ければファイル名）
  "items": [
    "はじめに.md",
    { "file": "guide/01_basic.md", "title": "基本の書き方" },
    { "group": "作業手順", "items": ["work/準備.md", "work/手順.md"] },
    { "group": "開発資料", "open": false, "dir": "dev", "sort": "mtime", "exclude": ["_*", "old"] }
  ]
}
```

| 項目 | 意味 |
|---|---|
| `"a.md"` | 文書（Markdown・テキスト・CSV / TSV）。ファイル名で出ます |
| `"file"`・`"title"` | 文書と、その表示名 |
| `"group"`・`"items"`・`"open"` | グループ。入れ子にできます。`"open": false` なら閉じた状態で始まります（既定は開く） |
| `"dir"` | フォルダの中の文書を、下の階層ごとまとめて入れます。`"group"` と一緒ならそのグループの中に、`"dir"` だけならその位置に入ります |
| `"sort"` | `"dir"` のファイルの並べ方。`"name"`（名前順。既定）か `"mtime"`（更新日の新しい順） |
| `"exclude"` | `"dir"` から除くもの（文字列か配列。`*` と `?` が使えます）。`/` を含まなければファイルやフォルダの名前と、含めば `"dir"` からのパスと比べます |

- パスはインデックスのあるフォルダからの相対です。`//` と `/* */` のコメント、末尾のカンマを書けます。文字コードは UTF-8 です
- 最初に開くのは、開いているグループの中で一番上の文書です。並べていない文書も、リンクからは開けます
- 書き方の違う項目や無いファイルは飛ばして、下の帯に知らせます（全部は標準エラーに出ます）。中身の無いグループは出ません
- インデックスを書き換えると、一覧も変わります。書きかけで読めない間は、前の一覧のままです
- 手で開け閉めしたグループは、別のフォルダやインデックスを開くか、アプリを終わるまで覚えています

## フォントの置き場所

同梱のフォント（Noto）は `data/` から読みます。ほかのアプリと 1 組を共用したいときは、実行ファイルの隣に
`mdyomu.json`（実行ファイル名の拡張子を `.json` に替えた名前）を置いて、フォントのフォルダを書きます。

```jsonc
{
  // フォントを探すフォルダ。相対パスはこのファイルのあるフォルダから
  "fonts": ["../fonts"]
}
```

- 探す順は 環境変数 `JTYPESET_FONT_PATH`（Windows は `;` 区切り）→ `mdyomu.json` の `"fonts"` → `data/` → OS のフォント。
  本文の既定フォントは、そのあとに共有フォントフォルダ（Windows は `%LOCALAPPDATA%\wamsoft\fonts`）も見ます
- `"fonts"` は文字列 1 つか文字列の配列。`//` と `/* */` のコメント、末尾のカンマを書けます。書式が違うときは使わずに標準エラーへ警告を出します
- macOS の .app では `mdyomu.app/Contents/MacOS/mdyomu.json` です
- 書式は jtypeset の決まりで、jtypeset を使うほかのツールも同じ書き方で読みます

## 設定の既定を配布側で決める

同じ `mdyomu.json` の `"defaults"` に、設定の既定を書けます。文書と一緒に配るときに、`.txt` を横書きで開かせたい場合などに使います。

```jsonc
{
  "fonts": ["../fonts"],
  // 本人が変えていない設定に使う値
  "defaults": { "textWriting": "horizontal" }
}
```

効く順は、起動オプション → 本人が画面で選んだ設定 → `"defaults"` → 組み込みの既定 です。「すべての設定を既定に戻す」は `"defaults"` の値に戻します。

| キー | 値（最初が組み込みの既定） |
|---|---|
| `lang`・`theme` | `"auto"` `"ja"` `"en"`・`"light"` `"sepia"` `"dark"` |
| `view` | `"scroll"`（連続）`"page"`（ページ） |
| `writing`・`font`・`size`・`lineHeight` | 連続表示の本文。`"auto"` `"horizontal"` `"vertical"`・`"auto"` `"serif"` `"sans"`・0〜40（pt。0 = 文書のまま）・0〜4（0 = 文書のまま） |
| `pageWriting`・`pageFont`・`pageSize`・`pageLineHeight` | ページ表示の本文。値は上と同じ |
| `paper`・`margin`・`columns` | `"auto"` `"A4"` `"A5"` `"B5"` `"B6"` `"文庫"` `"新書"`・0〜50（mm。0 = 文書のまま）・0〜3（0 = 文書のまま） |
| `header`・`folio` | 柱・ノンブル。`"auto"` `"on"` `"off"` |
| `spread`・`spreadCover` | 見開きにする（`false`）・1 ページ目を単独にする（`true`） |
| `textWriting`・`textFormat` | `.txt` の書字方向と記法。`"vertical"` `"horizontal"`・`"text"` `"plain"` |
| `autoEnglish`・`verticalQuotes`・`tcyDigits`・`uprightCapitals` | `.txt` の英字と縦書きの組み方。`true`・`true`・0〜4（`2`）・0〜6（`0`） |
| `zoom`・`sidebar`・`dpiScale` | 拡大率 0.25〜8（`1`）・左の欄を出す（`true`）・OS の拡大率に合わせる（`true`） |

- `writing` と `pageWriting` は Markdown の書字方向を上書きします。`.txt` には効かず、`textWriting` だけで決まります
- 無いキーや使えない値は飛ばして、標準エラーへ警告を出します
- 本人の設定（`state.json`）には、既定から変えた項目だけを保存します。既定と同じ値を選んだ項目は、あとで `"defaults"` を変えるとそれに従います
- 全部の項目を保存していた 0.2.0 までの `state.json` は、最初に読むときに、組み込みの既定と同じ値を「変えていない」とみなします
- `--snapshot` にも効きます（本人の設定は読みません）。窓を出さない `--export-pdf` には、本人の設定も `"defaults"` も効きません

## 安全のための制限

開く文書は、信頼できないもの（ダウンロードしたものなど）として扱います。

- リンクで OS に渡す（ブラウザ・メールで開く）のは `http:` `https:` `mailto:` だけです。それ以外（`file:`、実行ファイルへのパス、
  独自のプロトコル）は開かずに下の帯に出します
- front matter の外部コマンドのハンドラ（`math.handler: command`）は使いません
- 文書のフォルダの外のネットワークのパス（`\\host\share`。シンボリックリンク経由も）の画像・フォント・リンク先は開きません
  （Windows で SMB に繋ぎに行かないように）。読むファイルは 256MB まで、画像は 6400 万画素までです
- 深い入れ子・大きすぎる図・巨大な展開で、落ちたり止まったりしないように上限を掛けています（jtypeset の `md::Safety` と入れ子の上限）
- フォルダの一覧は、シンボリックリンク・ジャンクションのフォルダをたどりません。大きなフォルダは裏で読み、見る項目の数に上限があります

## 使っているライブラリ

| ライブラリ | 用途 | ライセンス |
|---|---|---|
| [jtypeset](https://github.com/wamsoft/jtypeset) | 組版（Markdown の変換・行分割・ページ組版・PDF） | MIT |
| [glyphware](https://github.com/wamsoft/glyphware) | フォント層（FreeType + HarfBuzz の包み、SheenBidi） | MIT |
| [kzpocket](https://github.com/wamsoft/kzpocket) | UI の実行環境（PocketJS の .pkb を動かす） | MIT |
| [PocketJS](https://github.com/wamsoft/pocketjs)（fork、`krkrz-text-provider`） | UI の記述（Solid + Tailwind 風のクラス）とコンパイラ | MIT |
| [QuickJS-ng](https://github.com/quickjs-ng/quickjs) | UI の JavaScript エンジン | MIT |
| [SDL3](https://libsdl.org/) | 窓・入力・描画（SDL_Renderer） | zlib |
| [FreeType](https://freetype.org/) | フォントの読み込み・ラスタ化 | FTL |
| [HarfBuzz](https://harfbuzz.github.io/) | シェイピング・PDF のサブセット化 | MIT |
| [SheenBidi](https://github.com/Tehreer/SheenBidi) | 双方向テキスト（UAX #9） | Apache-2.0 |
| [libunibreak](https://github.com/adah1972/libunibreak) | 行分割の機会（UAX #14） | zlib |
| [md4c](https://github.com/mity/md4c) | Markdown の解析 | MIT |
| [Lexilla](https://github.com/ScintillaOrg/lexilla) | コードブロックの色付け | Lexilla / Scintilla |
| [MicroTeX](https://github.com/NanoMichael/MicroTeX) | LaTeX 数式 | MIT |
| [tinyxml2](https://github.com/leethomason/tinyxml2) | MicroTeX の数式フォントの定義の読み込み | zlib |
| [libpng](http://www.libpng.org/pub/png/libpng.html) / [zlib](https://zlib.net/) | PNG・圧縮 | libpng / zlib |
| [stb_image](https://github.com/nothings/stb) | 画像の読み込み | MIT / Public Domain |
| [nlohmann/json](https://github.com/nlohmann/json) | アプリと UI のやりとり・設定 | MIT |
| [Noto Sans / Serif JP](https://fonts.google.com/noto)、Noto Sans Symbols 2、Noto Color Emoji | 同梱のフォント | SIL OFL 1.1 |

使っている版は、wamsoft のもの（jtypeset・glyphware・kzpocket・PocketJS）は `cmake/pins.cmake` で固定したコミット、
ほかは `vcpkg.json` の baseline のものです。配布物には各ライブラリとフォントの使用許諾を `licenses/` に同梱しています
（一覧は `licenses/THIRD-PARTY.txt`）。

---

ここから下は開発者向けです。

## ビルド

`VCPKG_ROOT` を設定しておきます。依存（jtypeset・glyphware・kzpocket・PocketJS）は、隣（`../typeset` など）か
`local.mk` で指定した checkout があればそれを、無ければ GitHub から取ります。PocketJS の C SDK を作るのに bun と Rust（cargo）が要ります。

GitHub から取るときの依存（jtypeset・glyphware・kzpocket・PocketJS）の版は、コミットに固定しています（`cmake/pins.cmake`）。
リリースを作り直しても同じものができるようにするためで、タグで作るリリースは固定されていないと止まります（`release` の `pins`）。

**依存を進めたら固定も上げます。** 隣の checkout を進めて mdyomu で確かめたら、その checkout を push してから `make pin` を実行し、
書き換わった `cmake/pins.cmake` をコミットします（checkout があればその HEAD、無ければ GitHub の枝の先。`DEPS="typeset kzpocket"`
で一部だけ、`DEPS="typeset=<40 桁の hash>"` で任意のコミット）。上げ忘れると、リリースは古い版の依存で作られます。
見張りとして、checkout の HEAD が固定の版と違うと configure（`make prebuild`）が警告を出します。

```bash
make fontdata      # Noto フォント → data/
make prebuild      # cmake --preset（local.mk の GLYPHWARE_DIR / KZPOCKET_DIR / POCKETJS_DIR / POCKET_SDK_DIR を渡す）
make build
make run ARGS=path/to/file.md
make ui            # ui/ を直したら data/mdyomu.pkb を作り直す（PocketJS の checkout は POCKETJS_DIR）
make package       # 配布物を dist/ に
```

## 配布物の作り方

`make package`（`tools/package.py`）で、OS ごとに配置版とインストーラ版を作ります（Windows のインストーラは Inno Setup、
macOS は .dmg、Linux は .deb）。

- 中身は実行ファイルと `data/`（UI・ようこそ・Noto フォント・MicroTeX の数式フォント）・`licenses/`・`README.txt`。
  `data/` は実行ファイルの場所（とその親）から探すので、どこに置いても、どこから起動してもかまいません
- 配置版（Windows / Linux）は `portable.txt` を同梱し、設定を同じフォルダの `settings/` に置きます
- リリースは GitHub Actions の `release`（タグ `v*` を push すると Release の下書きに付く）。開発中は CI を使わず、
  区切りで各 OS の実機で確かめます
- Windows 版は、リリースの処理の中で Azure Artifact Signing の署名を付けます（承認が要ります。手元の `make package` では
  付きません）。準備と運用は [docs/release-signing.md](docs/release-signing.md)
- macOS 版は ad-hoc 署名だけで公証していません
- アイコンは `packaging/icon/mdyomu.svg`。直したら `python tools/make_icons.py`（Inkscape と Pillow が要る）で ico / icns / png を作り直してコミットします
- README のスクリーンショット（`docs/images/`）は、配置版を展開した `mdyomu --snapshot` で撮っています（手元の設定が写らないように）

### Linux の配布物と glibc

Linux のバイナリは、ビルドに使った glibc より古い環境では動きません。新しいディストリビューションでそのまま作ると、
算術関数（`acosf`・`sqrtf` など）や `__isoc23_strtol` が新しい symbol version になるためで、コード側では避けられません。
たとえば Ubuntu 26.04（glibc 2.43）で作ったものは Ubuntu 24.04 でも起動しません。

そこで Linux の配布物は **Debian 11 / glibc 2.31 のコンテナ**で作ります（`packaging/linux/Dockerfile`）。土台は
Valve の Steam Linux Runtime 3.0 "sniper" SDK の公開イメージで、SDL3 が要る X11 / Wayland の開発パッケージが最初から
入っています。そこに cmake・vcpkg と、PocketJS の C SDK 用の bun・Rust を足します。

```bash
make deb-image          # mdyomu-build を作る（初回のみ。10 分ほど）
make deb                # コンテナでビルドして dist-sniper/ に配置版と .deb
```

cmake と vcpkg を入れた sniper のイメージが手元にあるなら、それを土台にすると入れ直さずに済みます。

```bash
docker build -t mdyomu-build --build-arg BASE_IMAGE=<手元のイメージ> packaging/linux
```

できたものは glibc 2.29 以降・libstdc++6 9 以降で動きます（Debian 10 / Ubuntu 20.04 以降）。
`.deb` の `Depends` は `tools/package.py` が**実行ファイルの記号の版から実測して書く**ので、手元で作ったものも
CI で作ったものも、常にその成果物の実際の下限が入ります（下限を手書きすると、ビルド環境と食い違ったまま配ってしまうため）。

CI の `release` も同じコンテナで作ります（`build-linux` ジョブ）。ランナーの OS でビルドすると、そのランナーの glibc
以降でしか動かないものになり、ランナーが退役するたびに下限が黙って上がってしまうからです。できた `.deb` は Debian 11
に実際に `apt install` して、実行・組版・`apt remove` まで確かめます。

手元のツールチェインで作った `dist/` のもの（`make package`）は動作確認用です。配るものは `make deb` で作ります。

## 構造

```
src/main.cpp        起動・引数・data/ の場所探し
src/app.*           窓とメインループ。本文（タイル）を帯の間に描き、その上に UI を重ねる。入力・設定・状態の保存
src/document.*      文書: Markdown を jtypeset の typeset_md で Flow にし、連続モードで組み、索引を作る。幅を変えての組み直し。CSV / TSV は表のデータにする（表示は kzpocket の TableView）
src/tiles.hpp       本文の表示位置とタイル（横幅いっぱい × 512px の帯。ワーカースレッドで見えている所と上下を先に描く）
src/marks.*         選択範囲と検索の当たりの強調（タイルは汚さず、組み立てた画面に掛け合わせる）
src/library.*       フォルダの文書の一覧・インデックスの読み込み（裏のスレッドで走査）、最近使ったもの、設定と前回の状態
src/ui_layer.*      まわりの UI: PocketJS の .pkb を kzpocket の PocketView で動かす
src/sdl_mesh2d.*    kzpocket が UI を描く 2D メッシュの関数表を SDL_Renderer で実装
ui/main.tsx         UI（上下の帯・左の欄・検索欄・設定・PDF の欄）。make ui で data/mdyomu.pkb にコンパイル
host/               UI とアプリの約束（pocket.host.json）
data/               mdyomu.pkb・ようこそ・使い方（manual.*.md）（フォントは make fontdata で取る）
tools/              package.py（配布物）、pin_deps.py（依存の固定）、make_icons.py（アイコン）、build_ui.sh（UI のコンパイル）
packaging/          各 OS の配布物の材料
```

## 実装のポイント

- **本文はアプリ、まわりは UI**: 本文は jtypeset の連続モード（ページに分けずに 1 本で組み、ブロックごとの表示リストにする）で
  組み、ラスタ backend でタイルに描きます。上下の帯・左の欄・ダイアログは PocketJS（Solid の JSX）で書き、kzpocket で動かして
  本文の上に重ねます。アプリ → UI は状態を丸ごと JSON で送り、UI → アプリは操作を JSON 1 行で返します
- **GPU は使わない**: kzpocket が UI を描くのに要るのはテクスチャの作成・更新・解放と 2D メッシュの描画の 4 つだけなので、
  SDL_Renderer で実装しています（各 OS の描画 API で動き、kzgpu 本体は要らない）
- **見えている所だけ描く**: 文書をブロックの縦位置（縦書きは右からの位置）で二分探索し、ブロックの中は帯の索引で引いて、
  見えている行だけをワーカースレッドでタイルに描きます（縦書きは列のタイル）。タイルの切り方によらず同じ絵になるように、ブロックの原点を整数ピクセルに置きます
- **幅を変えたときの組み直し**: シェイピングの結果をキャッシュして行分割からやり直し、さらに見えている所のブロックだけを先に
  組み直して見せます（残りは後から）。組み直しの前後で同じ行が同じ位置に来るよう、位置を控えて戻します
- **ページ表示**: 同じ Flow を判型のページに組み（縦書き・段組もそのまま）、ページの絵を並べます。縦書きの単ページは
  ページを 1 ブロックとする縦組みの連続文書にして、連続表示の縦書きと同じ仕組みで横へ送ります。PDF の書き出しも同じ結果から
- **信頼できない文書**: 上の「安全のための制限」の通り。制限の中身は jtypeset の `md::Safety` と、アプリ側のリンクの扱い

設計の経緯・段階・進捗は [検討.md](検討.md) にあります。

## 使用許諾

MIT License（[LICENSE](LICENSE)）。配布物に同梱するライブラリとフォントの使用許諾は `licenses/`（一覧は `licenses/THIRD-PARTY.txt`）。
