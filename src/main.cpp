/**
 * mdyomu — jtypeset で Markdown を組んで読むデスクトップ用ビューワー
 *
 *     mdyomu [options] [input.md | folder | index.json]
 *
 * 窓での操作:
 *  - ホイール・↑↓・PageUp/PageDown・Home/End でスクロール、Shift+ホイール・←→ で横スクロール（文書が窓より広いとき）
 *  - Ctrl+ホイール・+/- で拡大縮小、0 で 100%。M でリフロー（窓の幅で組み直す）の切り替え
 *  - 左の目次の項目を押すと飛ぶ。Ctrl+B で目次の出し入れ
 *  - リンクをクリックで開く（文書内・脚注は飛ぶ。Backspace / Alt+← で戻る、Alt+→ で進む）。ドラッグで選択、Ctrl+C で写す、Ctrl+A で全選択
 *  - Ctrl+F で検索（Enter / F3 で次、Shift+Enter / Shift+F3 で前、Esc で閉じる）
 *  - Ctrl+O で開く、Ctrl+Shift+O でフォルダを開く（ファイル・フォルダを窓に落としても開く）。開いている文書が
 *    書き換わったら読み直す（見ている行はそのまま）。F5 / Ctrl+R で読み直す、Ctrl+Q で終わる
 */
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "app.hpp"
#include "library.hpp"
#include "typeset/font/font_files.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

using namespace mdyomu;
namespace fs = std::filesystem;

namespace {

#ifndef MDYOMU_VERSION
#define MDYOMU_VERSION "unknown"
#endif

const char* kUsage =
    "usage: mdyomu [options] [input.md | folder | index.json]\n"
    "\n"
    "  -v, --version         版を表示して終わる\n"
    "  --set KEY=VALUE       設定を 1 つ上書きする（front matter と同じキー。複数可）\n"
    "  --zoom Z              拡大率（1 = 96dpi 相当）\n"
    "  --no-dpi-scale        OS の表示の倍率を使わない（Windows・X11 では 1 論理 px を 1 画素で出す）\n"
    "  --scale N             表示の倍率を N × 画素密度にする（100% の画面で高解像度の表示を試す）\n"
    "  --fixed               窓の幅で組み直さない（設定の幅で組んで画として拡大する）\n"
    "  --find TEXT           検索して当たりを強調する\n"
    "  --lang LANG           UI の言語: auto / ja / en（既定は設定のまま、初回は OS に従う）\n"
    "  --theme THEME         配色: light / sepia / dark\n"
    "  --page                ページ単位で表示する（段組・見開きもこちら）\n"
    "  --spread              ページ表示を見開きにする（縦置きの判型のとき。1 ページ目は単独）\n"
    "  --spread-pair         見開きを 1 ページ目から組にする（1–2、3–4 …）\n"
    "  --export-pdf PDF      窓を出さずに PDF に書き出して終わる（ページ表示の設定で）\n"
    "  --notes MODE          脚注の置き方: end（文末注。既定）/ section（節末注）/ none（置かない）\n"
    "  --snapshot PNG        窓を出さずに 1 画面（UI 込み）を PNG にする\n"
    "  --view WxH            --snapshot の窓の大きさ（ポイント。既定 1280x800）\n"
    "  --scroll PT           --snapshot の表示位置（文書の始端からの pt。縦書きは右端から）\n"
    "  --setting KEY=VALUE   --snapshot の設定を 1 つ変える（設定のダイアログと同じ名前。繰り返せる）\n"
    "  --panel pdf|help      PDF の欄か使い方を出して始める\n"
    "  --settings-tab TAB    設定のダイアログをこのタブで出す（view / page / text / system）\n";

/// data/（UI のパッケージとフォント）のあるフォルダを探す: 実行ファイルの場所とその親（ビルドフォルダから動かすとき）。
/// 今のフォルダは見ない（.md を関連付けで開くと今のフォルダが文書のフォルダになることがあり、そこに置かれた
/// data/mdyomu.pkb・フォント・portable.txt を読んでしまう）
fs::path findRoot() {
    std::vector<fs::path> candidates;
    if (const char* base = SDL_GetBasePath()) {
        fs::path p = fs::u8path(base);
        for (int i = 0; i < 6 && !p.empty(); ++i) {
            candidates.push_back(p);
            const fs::path parent = p.parent_path();
            if (parent == p) break;
            p = parent;
        }
    }
    for (const fs::path& c : candidates) {
        std::error_code ec;
        if (fs::exists(c / "data" / "mdyomu.pkb", ec)) return c;
    }
    throw std::runtime_error("data/mdyomu.pkb not found (keep data/ next to the executable)");
}

int run(int argc, char** argv) {
    AppOptions o;
    // ビューワーではリンクを色付きの下線にし、URL を脚注に落とさない（--set で上書きできる）
    o.load.overrides.set("links", typeset::md::Value::makeString("none"));
    o.load.overrides.set("link_color", typeset::md::Value::makeString("#1a5fb4"));
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto need = [&](const char* name) -> std::string {
            if (i + 1 >= argc) throw std::runtime_error(std::string(name) + " needs a value");
            return argv[++i];
        };
        if (a == "-h" || a == "--help") {
            std::fputs(kUsage, stdout);
            return 0;
        } else if (a == "-v" || a == "--version") {
            std::printf("mdyomu %s\n", MDYOMU_VERSION);
            return 0;
        } else if (a == "--zoom") {
            o.zoom = static_cast<float>(std::atof(need("--zoom").c_str()));
        } else if (a == "--find-list") {
            o.findList = true;
        } else if (a == "--setting") {
            const std::string kv = need("--setting");
            const size_t eq = kv.find('=');
            if (eq == std::string::npos) throw std::runtime_error("--setting needs KEY=VALUE");
            o.settings.emplace_back(kv.substr(0, eq), kv.substr(eq + 1));
        } else if (a == "--panel") {
            o.panel = need("--panel");
        } else if (a == "--settings-tab") {
            o.settingsTab = need("--settings-tab");
        } else if (a == "--page") {
            o.page = true;
        } else if (a == "--spread" || a == "--spread-pair") {
            o.page = true;
            o.spread = true;
            o.spreadPair = a == "--spread-pair";
        } else if (a == "--export-pdf") {
            o.exportPdf = pathString(fs::absolute(fs::u8path(need("--export-pdf"))));
        } else if (a == "--lang") {
            o.lang = need("--lang");
        } else if (a == "--theme") {
            o.theme = need("--theme");
        } else if (a == "--set") {
            const std::string kv = need("--set");
            const size_t eq = kv.find('=');
            if (eq == std::string::npos || eq == 0) throw std::runtime_error("--set needs KEY=VALUE: " + kv);
            o.load.overrides.set(kv.substr(0, eq), typeset::md::parseYamlScalar(kv.substr(eq + 1)));
        } else if (a == "--notes") {
            const std::string m = need("--notes");
            if (m == "end") o.load.notes = typeset::page::NotePlacement::End;
            else if (m == "section") o.load.notes = typeset::page::NotePlacement::Section;
            else if (m == "none") o.load.notes = typeset::page::NotePlacement::None;
            else throw std::runtime_error("--notes needs end, section or none");
        } else if (a == "--no-dpi-scale") {
            o.dpiScale = false;
        } else if (a == "--scale") {
            o.forceScale = static_cast<float>(std::atof(need("--scale").c_str()));
            if (!(o.forceScale > 0.0f)) throw std::runtime_error("--scale needs a number > 0");
        } else if (a == "--fixed") {
            o.reflow = false;
        } else if (a == "--find") {
            o.find = need("--find");
        } else if (a == "--snapshot") {
            o.snapshot = need("--snapshot");
        } else if (a == "--view") {
            const std::string s = need("--view");
            if (std::sscanf(s.c_str(), "%dx%d", &o.viewW, &o.viewH) != 2) throw std::runtime_error("--view needs WxH");
        } else if (a == "--scroll") {
            o.scroll = std::atof(need("--scroll").c_str());
        } else if (!a.empty() && a[0] == '-') {
            throw std::runtime_error("unknown option: " + a);
        } else {
            o.input = a;
        }
    }

    // 文書とスナップショットのパスは今のフォルダからの相対なので、フォルダを移る前に絶対パスにする
    if (!o.input.empty()) {
        o.input = pathString(fs::absolute(fs::u8path(o.input)));
        std::error_code ec;
        // フォルダか、文書を並べたインデックス（.json）を渡されたら、左の欄に一覧を出す
        if (fs::is_directory(fs::u8path(o.input), ec) || isIndexFile(fs::u8path(o.input))) {
            o.folder = o.input;
            o.input.clear();
        }
    }
    if (!o.snapshot.empty()) o.snapshot = pathString(fs::absolute(fs::u8path(o.snapshot)));
    // 本文のフォントは data/ からの相対で探す（Markdown 変換器の既定）ので、data/ のあるフォルダへ移る
    const fs::path root = findRoot();
    fs::current_path(root);
    o.uiPackage = pathString(root / "data" / "mdyomu.pkb");
    // 配置版（zip を展開しただけ）は portable.txt を同梱し、状態をこのフォルダの settings/ に置く（ユーザーのフォルダを汚さない）
    {
        std::error_code ec;
        if (fs::exists(root / "portable.txt", ec)) o.prefDir = pathString(root / "settings");
    }
    // 配布物には MicroTeX（数式）の資源を data/microtex_res に入れる（ビルドしたツリーではビルドのときの場所が既定）
    {
        std::error_code ec;
        const fs::path res = root / "data" / "microtex_res";
        if (!o.load.overrides.has("math") && fs::is_directory(res, ec)) {
            typeset::md::Value math = typeset::md::Value::makeMap();
            math.set("res_dir", typeset::md::Value::makeString(pathString(res)));
            o.load.overrides.set("math", math);
        }
    }
    // フォントの探し先: 環境変数 JTYPESET_FONT_PATH → 実行ファイルの隣の mdyomu.json の "fonts"（相対パスは json の
    // フォルダから）→ data/。本文の既定フォントも Markdown 変換器が同じ順で探す
    std::vector<std::string> fontDirs;
    {
        std::string configError;
        fontDirs = typeset::font::appFontDirs("JTYPESET_FONT_PATH", &configError);
        if (!configError.empty()) std::fprintf(stderr, "warning: フォントの設定ファイルを読めません: %s\n", configError.c_str());
        fontDirs.push_back(pathString(root / "data"));
        // 同じファイルの "defaults" は設定の既定（本人が変えていない項目に効く）
        const std::string config = typeset::font::appConfigPath();
        std::vector<std::string> warnings;
        o.defaults = settingsDefaults(fs::u8path(config), warnings);
        if (configError.empty()) {   // JSON として読めないときの警告は上で出している
            for (const std::string& w : warnings) std::fprintf(stderr, "warning: %s: %s\n", config.c_str(), w.c_str());
        }
    }
    // ☰ ▾ ▸ ▴ などの記号は Noto Sans JP に無いので、同梱の Noto Sans Symbols 2 で補う（どの OS でも同じ字形にする）
    for (const char* f : {"data/NotoSansJP-Regular.otf", "data/NotoSansSymbols2-Regular.ttf", "C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/meiryo.ttc",
                          "/System/Library/Fonts/ヒラギノ角ゴシック W4.ttc",
                          "/System/Library/Fonts/Apple Symbols.ttf",   // ▾ ▸ など（Noto Sans JP にもヒラギノにも無い）
                          "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                          "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                          "data/Noto-COLRv1.ttf"}) {
        const std::string name = f;
        if (name.rfind("data/", 0) == 0) {
            const std::string found = typeset::font::findFontFile(name.substr(5), fontDirs);
            if (!found.empty()) o.uiFonts.push_back(found);
        } else {
            o.uiFonts.push_back(name);
        }
    }
    if (o.input.empty() && o.folder.empty()) {
        const fs::path welcome = root / "data" / "welcome.md";
        std::error_code ec;
        if (fs::exists(welcome, ec)) {
            o.input = pathString(welcome);
            o.welcome = true;
        }
    }
    if (!o.exportPdf.empty()) {
        if (o.input.empty()) throw std::runtime_error("--export-pdf needs an input file");
        const std::string err = exportPdf(o.input, o.load, o.exportPdf);
        if (!err.empty()) throw std::runtime_error(err);
        std::printf("%s\n", o.exportPdf.c_str());
        return 0;
    }
    return runApp(o);
}

#ifdef _WIN32
/// GUI サブシステムの exe はコンソールを持たないので、標準出力・標準エラーを繋ぎ直す。
/// リダイレクト・パイプで渡されたハンドルがあればそれをそのまま使い（CRT が既に繋いでいる）、
/// 無いものだけ親のコンソール（cmd・PowerShell から叩いたとき）に繋ぐ。エクスプローラーや
/// start から起動したときは親にコンソールが無いので何もしない（窓は出ない）
void attachParentConsole() {
    auto missing = [](DWORD which) {
        const HANDLE h = GetStdHandle(which);
        return h == nullptr || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN;
    };
    const bool needOut = missing(STD_OUTPUT_HANDLE);
    const bool needErr = missing(STD_ERROR_HANDLE);
    if (!needOut && !needErr) return;
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    FILE* f = nullptr;
    if (needOut) freopen_s(&f, "CONOUT$", "w", stdout);
    if (needErr) freopen_s(&f, "CONOUT$", "w", stderr);
    SetConsoleOutputCP(CP_UTF8);
}
#endif

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    attachParentConsole();
#endif
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        logError(std::string("mdyomu: ") + e.what());
        return 1;
    }
}
