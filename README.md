# mdyomu

jtypeset（縦書き・横書きの日本語組版）で Markdown を組んで読む、デスクトップ用のビューワー（Windows / macOS / Linux）。
本文は jtypeset、まわりの UI（メニュー・フォルダの一覧・目次）は PocketJS（kzpocket）で作る。

状態: K6（配布）まで。設計・段階・進捗は [検討.md](検討.md)。

## ビルド

`VCPKG_ROOT` を設定しておく。依存（jtypeset・glyphware・kzpocket・PocketJS）は、隣（`../typeset` など）か
`local.mk` で指定した checkout があればそれを、無ければ GitHub から取る。PocketJS の C SDK を作るのに bun と Rust（cargo）が要る。

```bash
make fontdata      # Noto フォント → data/
make prebuild      # cmake --preset（local.mk の GLYPHWARE_DIR / KZPOCKET_DIR / POCKETJS_DIR / POCKET_SDK_DIR を渡す）
make build
make run ARGS=path/to/file.md
make ui            # ui/ を直したら data/mdyomu.pkb を作り直す
make package       # 配布物を dist/ に（Windows: zip、macOS: mdyomu.app の zip、Linux: tar.gz）
```

## 配布

`make package`（`tools/package.py`）で OS ごとに 2 つ作る。

| | 配置版（展開して置くだけ） | インストーラ版 |
|---|---|---|
| Windows | `mdyomu-<版>-windows-x64.zip` | `mdyomu-<版>-windows-x64-setup.exe`（Inno Setup。ユーザーごと、管理者なら全員にも） |
| macOS | `mdyomu-<版>-macos-<arch>.zip`（mdyomu.app） | `mdyomu-<版>-macos-<arch>.dmg` |
| Linux | `mdyomu-<版>-linux-x64.tar.gz` | `mdyomu_<版>_amd64.deb`（/opt/mdyomu、/usr/bin/mdyomu） |

- 中身は実行ファイルと `data/`（UI・ようこそ・Noto フォント・MicroTeX の数式フォント）・`licenses/`（使用許諾。一覧は
  `licenses/THIRD-PARTY.txt`）・`README.txt`。`data/` は実行ファイルの場所から探すので、どこに置いても、どこから起動してもよい
- 配置版（Windows / Linux）は `portable.txt` を同梱し、設定を同じフォルダの `settings/` に置く。インストーラ版と macOS は
  OS の決まった場所（`%APPDATA%\wamsoft\mdyomu` など）
- Windows のインストーラは任意で .md の「プログラムから開く」に加える（既定のアプリは変えない）。アンインストールで消える
- リリースは GitHub Actions の `release`（手動で走らせると artifact、タグ `v*` を push すると Release の下書きに付く）。
  macOS 版は ad-hoc 署名だけで公証していない（初回は右クリック →「開く」）。Windows も署名していない
- アイコンは `packaging/icon/mdyomu.svg`。直したら `python tools/make_icons.py`（Inkscape と Pillow が要る）で ico / icns / png を作り直してコミットする

## 安全のための制限

開く文書は信頼できないもの（ダウンロードしたものなど）として扱う。

- リンクで OS に渡す（ブラウザ・メールで開く）のは `http:` `https:` `mailto:` だけ。それ以外（`file:`、exe へのパス、独自の
  プロトコル）は開かずに下の帯に出す。相対パスの Markdown はアプリの中で開く
- front matter の外部コマンドのハンドラ（`math.handler: command`）は使わない
- 文書のフォルダの外の UNC（`\\host\share`）の画像・フォントは開かない（Windows で SMB に繋ぎに行かない）。
  読むファイルは 256MB まで、画像は 6400 万画素まで
- 深い入れ子・大きすぎる mermaid の図で落ちたり止まったりしない（jtypeset の `md::Safety` と入れ子の上限）
- フォルダの一覧はシンボリックリンク・ジャンクションのフォルダをたどらない

## 操作

- ホイール・↑↓・PageUp/PageDown・Home/End でスクロール、Ctrl+ホイール・＋/− で拡大縮小、0 で 100%
- M でリフロー（窓の幅で組み直す）の切り替え、F5 / Ctrl+R で読み直す
- 左の欄は目次とファイルのタブ。目次の項目を押すと飛ぶ。ファイルの欄はフォルダの中の Markdown（フォルダが無ければ最近使ったもの）。
  Ctrl+B で左の欄の出し入れ
- フォルダは「フォルダを開く」・Ctrl+Shift+O・窓に落とす・`mdyomu フォルダ` で開く。開いている文書が書き換わったら読み直す（見ている行はそのまま）
- リンクをクリックで開く（文書内は飛ぶ。Backspace / Alt+← で戻る、Alt+→ で進む）、ドラッグで選択、Ctrl+C で写す
- 上の帯の「ページ」でページ表示（判型のページを縦に並べる。縦書き・段組の文書もこのまま見られる）、縦置きの判型なら「見開き」（縦書きは右から左。1 ページ目を単独にするか 1 ページ目から組にするかは設定で選ぶ）。「PDF」で PDF に書き出す。
  コマンドラインでは `--page`、`--export-pdf out.pdf`（窓を出さずに書き出す。`--set writing=vertical` なども効く）
- 上の帯の「設定」・Ctrl+, で設定（言語 日本語 / English・配色 明るい / セピア / 暗い・文字の大きさ・行の高さ・本文の書体）。設定は次の起動にも残る
- 上の帯の「検索」・Ctrl+F で検索欄（日本語は IME で。Enter / F3 で次、Shift+Enter で前、「一覧」で当たりの一覧、Esc で閉じる）、Ctrl+O で開く（ファイルを窓に落としても開く）。相対パスの Markdown へのリンクはアプリの中で開く（ブラウザで開くのは http / https / mailto だけ）

## 使用許諾

MIT License（`LICENSE`）。配布物に同梱するライブラリとフォントの使用許諾は `licenses/`（一覧は `licenses/THIRD-PARTY.txt`）。
