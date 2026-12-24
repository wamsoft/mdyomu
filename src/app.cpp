#include "app.hpp"

#include <cctype>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <kzpocket/sdl/TextFieldInput.h>

#include "library.hpp"
#include "marks.hpp"
#include "tiles.hpp"
#include "typeset/backend/raster.hpp"
#include "typeset/image/image.hpp"
#include "typeset/text/utf.hpp"
#include "md_convert.hpp"
#include "ui_layer.hpp"

namespace mdyomu {

using namespace typeset;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

constexpr float kTopBar = 40.0f;       // 上の帯の高さ（ポイント。UI の論理 px と同じ）
constexpr float kBottomBar = 26.0f;    // 下の帯の高さ
constexpr float kSidebar = 260.0f;     // 目次の幅（出しているとき）
constexpr float kPdfPanel = 360.0f;    // PDF の欄の幅（UI の PDF_PANEL_W と同じ）
constexpr float kTableBar = 40.0f;     // 表の上の、絞り込みの帯の高さ（UI の TABLE_BAR と同じ）
constexpr double kSettleMs = 250.0;    // 窓の幅が変わらなくなってから全文を組むまで
constexpr double kAnimateMs = 1000.0;  // 入力や状態が変わったあと UI を動かし続ける時間（transition の分）
constexpr double kPollMs = 1000.0;     // 開いている文書の更新を見る間隔
constexpr double kScanMs = 3000.0;     // フォルダの一覧を走査し直す間隔

Uint32 g_openEvent = 0;                // 開くダイアログの結果（data1 に new した std::string。code 1 = フォルダ）。
                                       // code 3 はフォルダの走査が終わった（data1 は無し）

void postOpen(const char* const* files, Sint32 code) {
    if (!files || !files[0]) return;
    SDL_Event e{};
    e.type = g_openEvent;
    e.user.code = code;
    e.user.data1 = new std::string(files[0]);
    SDL_PushEvent(&e);
}
void SDLCALL onOpenDialog(void*, const char* const* files, int) { postOpen(files, 0); }
void SDLCALL onFolderDialog(void*, const char* const* files, int) { postOpen(files, 1); }
void SDLCALL onSaveDialog(void*, const char* const* files, int) { postOpen(files, 2); }

/// 控えた位置の段落の文字列（段落の無いブロックなら空）
std::u16string anchorText(const page::ContinuousDocument& d, const view::ScrollAnchor& a) {
    if (!a.valid || a.para == static_cast<size_t>(-1)) return {};
    for (const page::BlockResult& b : d.blocks) {
        if (b.kind == a.kind && b.blockIndex == a.blockIndex && a.para < b.paragraphs.size()) {
            return *b.paragraphs[a.para].frag.text;
        }
    }
    return {};
}

/**
 * 文書を読み直したあと、控えた位置の段落を中身で探し直す（上に段落を足し引きするとブロックの番号がずれるので）。
 * 同じ文字列の段落のうち、前のブロックの番号にいちばん近いものへ控えを付け替える。見つからなければそのまま
 */
void rebaseAnchor(const page::ContinuousDocument& d, view::ScrollAnchor& a, const std::u16string& text) {
    if (text.empty()) return;
    size_t best = static_cast<size_t>(-1), bestPara = 0, bestDist = static_cast<size_t>(-1);
    for (const page::BlockResult& b : d.blocks) {
        if (b.kind != a.kind) continue;
        for (size_t i = 0; i < b.paragraphs.size(); ++i) {
            if (*b.paragraphs[i].frag.text != text) continue;
            const size_t dist = b.blockIndex > a.blockIndex ? b.blockIndex - a.blockIndex : a.blockIndex - b.blockIndex;
            if (dist < bestDist) {
                best = b.blockIndex;
                bestPara = i;
                bestDist = dist;
            }
        }
    }
    if (best == static_cast<size_t>(-1)) return;
    a.blockIndex = best;
    a.para = bestPara;
}

/// 更新時刻（無ければ既定値）
fs::file_time_type mtimeOf(const std::string& path) {
    std::error_code ec;
    const fs::file_time_type t = fs::last_write_time(fs::u8path(path), ec);
    return ec ? fs::file_time_type{} : t;
}

class App {
public:
    explicit App(const AppOptions& o) : opt_(o), dpiGiven_(!o.dpiScale || o.forceScale > 0.0f), lo_(o.load) {}
    ~App() { shutdown(); }

    int run();

private:
    // ---- 初期化・後始末
    void init(bool hidden);
    void shutdown();

    // ---- 文書
    bool open(const std::string& path);            // 開けなければ false（理由はログに出す）
    void openHelp(bool show);                      // 使い方（data/manual.<言語>.md）を出す・読んでいた文書へ戻る
    void openPdf(bool show);                       // PDF の欄（左。ページの設定と保存）を出す・閉じる
    float leftWidth() const { return pdfOpen_ ? kPdfPanel : sidebar_ ? kSidebar : 0.0f; }   // 本文の左の欄の幅（UI の論理 px）
    void openFolder(const std::string& path);      // フォルダかインデックスを開いて一覧を出し、最初の文書を開く
    void openAny(const std::string& path);         // 渡されたものを、文書・フォルダ・インデックスの見分けをして開く
    void poll();                                   // 文書の更新を見て読み直す・フォルダを走査し直す
    void refreshFiles();                           // UI へ送るファイルの一覧を作り直す
    void relayout(const LoadOptions& next, int kind);   // 0 = 読み直す、1 = 全文、2 = 見えている所だけ
    void checkReflow();
    /// OS の倍率の設定をコマンドライン（--no-dpi-scale・--scale）が決めている
    bool dpiLocked() const { return dpiGiven_; }
    void openLink(const std::string& href);
    void jumpTo(double y);                         // 文書内で飛ぶ（戻る履歴に積む）
    void updateHeadings();                         // 組み直したら目次と見出しの位置を作り直す
    int currentHeading() const;                    // 表示の上端にかかっている節（無ければ -1）
    void runSearch(bool keepCurrent);
    void stepSearch(bool back);
    void copySelection();
    void openFind();                               // 検索欄を出して文字を受ける（表なら絞り込みの欄へ）
    bool fieldEvent(const SDL_Event& e);           // 文字の欄（検索・絞り込み）が使ったら true
    bool keepFindFocus(float x, float y) const;    // 検索欄のボタンや一覧を押したとき（続けて打てるように、欄の入力を終えない）
    bool tableAt(float x, float y) const;          // 表の上か（UI の論理 px。絞り込みの帯は含まない）
    void showTable(const kzpocket::sdl::TableView::Place& place = {});   // 開いた文書の表を出す（表でなければ片付ける）
    void closeFind(bool clear);
    SDL_FRect findRect() const;                    // 検索欄（と一覧）の矩形（UI の論理 px）
    json findState() const;
    void savePdf(std::string path);
    void fitPageWidth();                           // ページ表示でページが窓より広ければ幅に収まるまで縮める
    /// スクロールバー（本文の右端と下端に重ねる。ピクセル）。along = 読む向き（横組みは縦、縦組みは横で右が始め）
    struct ScrollBar {
        bool on = false;
        bool horizontal = false;   // 下端の横のバー
        bool rtl = false;          // 右が始め（縦組みの読む向き）
        SDL_FRect track{}, thumb{};
        double maxScroll = 0.0;    // pt
    };
    ScrollBar scrollBar(bool along) const;
    int barAt(float px, float py) const;           // その点のバー（0 = 無し、1 = 読む向き、2 = 直交）
    void dragBar(int bar, float px, float py);     // つまみを掴んだ所が点に来るようにスクロールする
    void drawScrollBars();
    void applySettings(bool relayoutDoc);          // 設定（文字の大きさ・書体・配色・言語）を組版と表示に移す
    const char* T(const char* ja, const char* en) const { return lang_ == "en" ? en : ja; }   // UI の言語で選ぶ

    // ---- 表示
    void updateSize();
    void setZoom(float z, float anchorX, float anchorY);
    void scrollBy(double px, double pxX = 0.0);
    Point toDoc(float px, float py) const;       // 窓のピクセル → 文書の pt
    bool inDocArea(float x, float y) const;       // UI の論理 px
    float uiX(float c) const { return c * pixelDensity_ / v_.density; }   // 窓の座標 → UI の論理 px
    void composeDocument();
    void frame();
    json uiState() const;
    void handleCommand(const json& c);
    void handleEvent(const SDL_Event& e);
    void touch() { animateUntil_ = Clock::now() + std::chrono::milliseconds((int)kAnimateMs); }
    bool animating() const { return Clock::now() < animateUntil_; }
    bool saveSnapshot(const std::string& path);

    AppOptions opt_;
    bool dpiGiven_ = false;            // --no-dpi-scale か --scale があった（設定の「OS の倍率に合わせる」は効かない）
    md::Value baseOverrides_;          // コマンドラインの上書き（設定はこの上に足す）
    std::string lang_ = "ja";          // UI の言語（設定の auto を OS の言語で決めたもの）
    bool settingsOpen_ = false;        // 設定のダイアログを出している（ポインタはすべて UI へ）
    std::string settingsTab_ = "view"; // 設定のダイアログのタブ: view / page / text / system
    bool debug_ = SDL_getenv("MDYOMU_DEBUG") != nullptr;
    LoadOptions lo_;
    Document doc_;
    View v_;
    Marks marks_;

    SDL_Window* win_ = nullptr;
    SDL_Surface* surface_ = nullptr;   // スナップショットの描き先（窓の代わり）
    SDL_Renderer* ren_ = nullptr;
    SDL_Cursor* hand_ = nullptr;
    SDL_Cursor* ibeam_ = nullptr;
    SDL_Cursor* arrow_ = nullptr;
    SDL_Texture* docTex_ = nullptr;
    int docTexW_ = 0, docTexH_ = 0;
    std::unique_ptr<TileCache> tiles_;
    std::unique_ptr<UiLayer> ui_;
    std::unique_ptr<kzpocket::sdl::TextFieldInput> field_;   // 入力中の文字の欄（"find" = 検索、"filter" = 表の絞り込み）
    SDL_FRect findField_{};            // 検索の文字の欄の場所（UI の論理 px）
    kzpocket::sdl::TableView table_;   // 表（.csv / .tsv を開いているとき）
    std::vector<uint32_t> buf_;

    int winW_ = 0, winH_ = 0;          // 窓（UI の論理 px = ピクセル / 表示の倍率）
    float pixelDensity_ = 1.0f;        // 窓の座標（イベント）→ ピクセル（macOS の Retina で 2。Windows は 1）
    float areaTop_ = 0.0f;             // 本文の領域の上端（ピクセル）
    float areaLeft_ = 0.0f;            // 本文の領域の左端（ピクセル。目次を出しているとき）
    bool sidebar_ = true;              // 目次を出す
    struct Heading {
        std::string title;
        int level = 1;
        double y = 0.0;                // 文書座標
    };
    std::vector<Heading> headings_;
    json toc_ = json::array();
    std::vector<double> forward_;      // 進む（戻ったときに積む）
    Library lib_;                      // フォルダの一覧・最近使ったもの
    json files_ = json::array();       // UI へ送るファイルの一覧（作り直すのは変わったときだけ）
    fs::file_time_type docMtime_{};    // 開いている文書の更新時刻
    Clock::time_point lastPoll_ = Clock::now();
    Clock::time_point lastScan_ = Clock::now();
    bool pendingFirstDoc_ = false;   // フォルダを開いたが直下に文書が無かった（走査が終わったら最初の文書を開く）
    std::vector<std::string> shownWarnings_;   // 知らせたインデックスの警告
    bool newFolder_ = false;         // 開いたばかりのフォルダ（最初の走査の結果で、打ち切ったことを知らせる）
    void scanDone();                 // 裏の走査が終わった
    std::string notice_;               // 下の帯に一時的に出す知らせ（「更新を読み直しました」など）
    Clock::time_point noticeUntil_ = Clock::now();
    bool running_ = true;
    bool docDirty_ = true;             // 本文の画面を組み立て直す
    Clock::time_point animateUntil_ = Clock::now();
    FrameStats last_;
    double lastReflowMs_ = -1.0;
    bool pendingFull_ = false;
    Clock::time_point lastReflow_ = Clock::now();
    std::string hoverHref_;
    std::vector<double> history_;     // 戻る
    // 使い方を出しているあいだ、読んでいた文書（閉じたら戻す）
    bool helpOpen_ = false;
    bool openingHelp_ = false;
    Document savedDoc_;
    kzpocket::sdl::TableView::Place savedPlace_;
    double savedY_ = 0.0, savedX_ = 0.0;
    std::vector<double> savedHistory_, savedForward_;
    std::string savedEncoding_;
    bool savedTableHeader_ = true;
    int savedLayoutGen_ = 0;
    int layoutGen_ = 0;                // 設定で組み直した回数（使い方から戻るとき、読んでいた文書を組み直すか決める）
    bool pdfOpen_ = false;             // PDF の欄を出している（ページ表示で見せる）
    float pdfZoom_ = 0.0f;             // PDF の欄を出す前の拡大率
    bool searching_ = false;           // 検索欄を出している（文字は field_ が受ける）
    bool findList_ = false;            // 検索結果の一覧を出す
    bool ignoreCase_ = true;           // 英字の大文字・小文字を区別しない
    bool dragging_ = false;            // 本文で選択している
    int barDrag_ = 0;                  // つまみを引いているバー（1 = 読む向き、2 = 直交）
    float barGrab_ = 0.0f;             // つまみの中の掴んだ位置（ピクセル。バーの向きに、始めの端から）
    int barHover_ = 0;                 // ポインタが乗っているバー
    bool uiPress_ = false;             // UI の上でボタンを押している
    float mouseX_ = -1.0f, mouseY_ = -1.0f;   // UI の論理 px
    float downX_ = 0.0f, downY_ = 0.0f;       // 本文で押した位置（ピクセル）
    std::string downHref_;
};

// ------------------------------------------------------------------------------

void App::init(bool hidden) {
    if (hidden) {
        // スナップショット: 窓を作らず、メモリ上の面にソフトウェア描画で描く（画面の無い CI でも 3 OS で同じに動く）
        surface_ = SDL_CreateSurface(opt_.viewW, opt_.viewH, SDL_PIXELFORMAT_ARGB8888);
        if (!surface_) throw std::runtime_error(std::string("SDL_CreateSurface: ") + SDL_GetError());
        ren_ = SDL_CreateSoftwareRenderer(surface_);
        if (!ren_) throw std::runtime_error(std::string("SDL_CreateSoftwareRenderer: ") + SDL_GetError());
        tiles_ = std::make_unique<TileCache>();
        ui_ = std::make_unique<UiLayer>(ren_, opt_.uiPackage, opt_.uiFonts);
        field_ = std::make_unique<kzpocket::sdl::TextFieldInput>(nullptr, [this](const std::string& s) { return ui_->textWidth(s); });
        return;
    }
    // IME: 変換中の文字は検索欄の中に自分で出す（候補の窓は OS のまま）
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(std::string("SDL_Init: ") + SDL_GetError());
    g_openEvent = SDL_RegisterEvents(1);
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    // 窓の大きさは窓の座標で渡す。Windows では窓の座標 = 画素なので、論理の大きさに主ディスプレイの倍率を掛ける
    // （macOS は窓の座標が論理のままで、内容の倍率は 1）
    float s0 = 1.0f;
    if (opt_.forceScale > 0.0f) s0 = opt_.forceScale;
    else if (opt_.dpiScale) s0 = std::max(1.0f, SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()));
    win_ = SDL_CreateWindow("mdyomu", static_cast<int>(opt_.viewW * s0), static_cast<int>(opt_.viewH * s0), flags);
    if (!win_) throw std::runtime_error(std::string("SDL_CreateWindow: ") + SDL_GetError());
    SDL_SetWindowMinimumSize(win_, static_cast<int>(560 * s0), static_cast<int>(360 * s0));
#if !defined(_WIN32) && !defined(__APPLE__)
    // Linux: 窓のアイコン（Windows は実行ファイルの資源、macOS は .app の icns を OS が使う）。cwd はデータの根
    for (const char* p : {"data/mdyomu.png", "packaging/icon/mdyomu.png"}) {
        if (auto img = typeset::image::loadFile(p)) {
            if (SDL_Surface* s = SDL_CreateSurfaceFrom(img->width, img->height, SDL_PIXELFORMAT_RGBA32, img->rgba.data(),
                                                       img->width * 4)) {
                SDL_SetWindowIcon(win_, s);
                SDL_DestroySurface(s);
            }
            break;
        }
    }
#endif
    ren_ = SDL_CreateRenderer(win_, nullptr);
    if (!ren_) throw std::runtime_error(std::string("SDL_CreateRenderer: ") + SDL_GetError());
    SDL_SetRenderVSync(ren_, 1);
    SDL_Log("mdyomu: renderer %s", SDL_GetRendererName(ren_));
    hand_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
    ibeam_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);
    arrow_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    tiles_ = std::make_unique<TileCache>();
    ui_ = std::make_unique<UiLayer>(ren_, opt_.uiPackage, opt_.uiFonts);
    field_ = std::make_unique<kzpocket::sdl::TextFieldInput>(win_, [this](const std::string& s) { return ui_->textWidth(s); });
}

void App::shutdown() {
    tiles_.reset();
    field_.reset();
    ui_.reset();   // UI のテクスチャを renderer より先に捨てる
    if (docTex_) SDL_DestroyTexture(docTex_);
    docTex_ = nullptr;
    if (hand_) SDL_DestroyCursor(hand_);
    if (ibeam_) SDL_DestroyCursor(ibeam_);
    if (arrow_) SDL_DestroyCursor(arrow_);
    hand_ = ibeam_ = arrow_ = nullptr;
    if (ren_) SDL_DestroyRenderer(ren_);
    ren_ = nullptr;
    if (surface_) SDL_DestroySurface(surface_);
    surface_ = nullptr;
    if (win_) {
        SDL_DestroyWindow(win_);
        win_ = nullptr;
        SDL_Quit();
    }
}

// ------------------------------------------------------------------------------
// 文書

bool App::open(const std::string& path) {
    bool ok = false;
    try {
        if (tiles_) tiles_->idle();
        LoadOptions next = lo_;
        if (v_.reflow && v_.width > 0) {
            next.widthPt = 0.0f;
            next.pageWidthPt = v_.width / v_.scale();     // 横組みの文書は窓の幅に
            next.pageHeightPt = v_.height / v_.scale();   // 縦組みの文書は窓の高さに
        }
        // 文字コードの選び直しは文書ごと（別の文書を開いたら判定に戻す）
        if (!doc_.opened() || fs::u8path(path) != fs::u8path(doc_.path)) {
            next.textEncoding = "auto";
            next.tableHeader = true;
        }
        if (helpOpen_ && !openingHelp_) {
            // 使い方を出しているときに別の文書を開いたら、使い方は閉じたことにする（読んでいた文書へは戻らない）
            helpOpen_ = false;
            savedDoc_ = Document{};
        }
        const auto t0 = Clock::now();
        Document nd = loadDocument(path, next);
        lastReflowMs_ = msSince(t0);
        doc_ = std::move(nd);
        lo_ = next;
        showTable();
        updateHeadings();
        v_.scrollY = v_.scrollX = 0.0;
        v_.clamp(doc_);
        marks_.clear();
        history_.clear();
        forward_.clear();
        pendingFull_ = false;
        if (!marks_.query.empty()) runSearch(false);
        if (win_) SDL_SetWindowTitle(win_, ("mdyomu — " + doc_.fileName()).c_str());
        if (tiles_) tiles_->setDesk(doc_.paged ? 0xFFC4C9D0u : 0xFFFFFFFFu);
        fitPageWidth();
        docMtime_ = mtimeOf(doc_.path);
        if (!openingHelp_) {   // 使い方は最近使ったものに入れない
            pendingFirstDoc_ = false;
            lib_.addRecent(fs::u8path(doc_.path));
            lib_.save();
        }
        refreshFiles();
        ok = true;
    } catch (const std::exception& ex) {
        logError(std::string("mdyomu: ") + ex.what());
    }
    docDirty_ = true;
    touch();
    return ok;
}

void App::openAny(const std::string& path) {
    std::error_code ec;
    const fs::path p = fs::u8path(path);
    if (fs::is_directory(p, ec) || isIndexFile(p)) openFolder(path);
    else open(path);
}

void App::openFolder(const std::string& path) {
    const bool index = isIndexFile(fs::u8path(path)) && !fs::is_directory(fs::u8path(path));
    if (!(index ? lib_.setIndex(fs::u8path(path)) : lib_.setFolder(fs::u8path(path)))) {
        logError((index ? "mdyomu: インデックスを開けない: " : "mdyomu: フォルダを開けない: ") + path);
        return;
    }
    lib_.tab = "files";
    if (!sidebar_) {
        sidebar_ = true;
        updateSize();
    }
    lastScan_ = Clock::now();
    newFolder_ = true;
    const fs::path first = lib_.firstDocument();   // 走査を待たずに直下から
    pendingFirstDoc_ = first.empty();
    if (!first.empty()) open(pathString(first));
    lib_.save();
    refreshFiles();
    touch();
}

void App::refreshFiles() {
    files_ = lib_.filesJson(doc_.opened() ? fs::u8path(doc_.path) : fs::path());
    // 上限で打ち切ったら末尾に印を残す（知らせは消えるので）。押しても何もしない（activate は範囲の外を無視する）
    if (lib_.truncated()) files_.push_back(json{{"n", T("…（大きいので一部だけ）", "… (partial: the folder is large)")}, {"d", 0}});
}

void App::poll() {
    lastPoll_ = Clock::now();
    // 開いている文書が書き換わったら読み直す（見ている行はそのまま。保存の途中で読めなければ次の機会に）
    if (doc_.opened() && !dragging_) {
        const fs::file_time_type t = mtimeOf(doc_.path);
        if (t != fs::file_time_type{} && t != docMtime_) {
            docMtime_ = t;
            relayout(lo_, 0);
            notice_ = T("更新を読み直しました", "Reloaded the updated file");
            noticeUntil_ = Clock::now() + std::chrono::seconds(3);
            touch();
        }
    }
    // フォルダを裏で走査し直す。間隔は前回かかった時間の 20 倍（最短 kScanMs）
    if (!lib_.folder().empty() && !lib_.scanning() &&
        msSince(lastScan_) >= std::max(kScanMs, lib_.lastScanMs() * 20.0)) {
        lastScan_ = Clock::now();
        lib_.startScan();
    }
}

void App::scanDone() {
    const bool changed = lib_.applyScan();
    lastScan_ = Clock::now();
    // インデックスは読み終わるまで最初の文書が決まらないので、別の文書を出していても開く（自分で何か開いたら pendingFirstDoc_ が落ちる）
    if (pendingFirstDoc_ && (!doc_.opened() || !lib_.index().empty())) {
        pendingFirstDoc_ = false;
        const fs::path first = lib_.firstDocument();
        if (!first.empty()) open(pathString(first));
    }
    if (newFolder_) {
        newFolder_ = false;
        if (lib_.truncated()) {
            notice_ = T("フォルダが大きいので、一覧は一部だけです", "The folder is large; only part of it is listed");
            noticeUntil_ = Clock::now() + std::chrono::seconds(4);
        }
    }
    // インデックスで読み飛ばした所を下の帯で知らせる（全部は標準エラーに出る）
    if (lib_.warnings() != shownWarnings_) {
        shownWarnings_ = lib_.warnings();
        if (!shownWarnings_.empty()) {
            notice_ = T("インデックス: ", "Index: ") + shownWarnings_.front();
            if (shownWarnings_.size() > 1) {
                const std::string n = std::to_string(shownWarnings_.size() - 1);
                notice_ += lang_ == "en" ? " (+" + n + " more)" : "（ほか " + n + " 件）";
            }
            noticeUntil_ = Clock::now() + std::chrono::seconds(8);
        }
    }
    if (changed) refreshFiles();
    touch();
}

void App::showTable(const kzpocket::sdl::TableView::Place& place) {
    if (field_ && (field_->Focused("filter") || (doc_.table && field_->Focused()))) field_->Blur();
    table_.Set(doc_.table, place);
    if (!doc_.table) return;
    searching_ = false;
    if (pdfOpen_) {   // 表は PDF にできないので、欄を閉じる
        openPdf(false);
        if (pdfZoom_ > 0.0f) v_.zoom = pdfZoom_;
    }
}

bool App::tableAt(float x, float y) const {
    return doc_.table && !settingsOpen_ && x >= leftWidth() && y >= kTopBar + kTableBar && y < winH_ - kBottomBar;
}

void App::relayout(const LoadOptions& next, int kind) {
    if (doc_.table && kind == 0) {   // 表は読み直すだけ。見ていた所と絞り込みはそのまま
        try {
            const auto t0 = Clock::now();
            doc_ = loadDocument(doc_.path, next);
            lastReflowMs_ = msSince(t0);
            docMtime_ = mtimeOf(doc_.path);
            lo_ = next;
            table_.Set(doc_.table, table_.CurrentPlace());
        } catch (const std::exception& ex) {
            logError(std::string("mdyomu: ") + ex.what());
        }
        touch();
        return;
    }
    if (!doc_.view) return;
    try {
        tiles_->idle();   // 組む間はワーカーにフォントを使わせない
        view::ScrollAnchor keep = view::scrollAnchorAt(doc_.view->doc, v_.scrollY);
        const std::u16string keepText = kind == 0 ? anchorText(doc_.view->doc, keep) : std::u16string();
        // 戻る・進むの位置も控えて、組み直したあとの位置に直す（拡大や窓の幅で履歴が消えないように）
        auto anchorsOf = [&](const std::vector<double>& ys) {
            std::vector<view::ScrollAnchor> a;
            for (double y : ys) a.push_back(view::scrollAnchorAt(doc_.view->doc, y));
            return a;
        };
        const std::vector<view::ScrollAnchor> histAnchors = kind == 0 ? std::vector<view::ScrollAnchor>() : anchorsOf(history_);
        const std::vector<view::ScrollAnchor> fwdAnchors = kind == 0 ? std::vector<view::ScrollAnchor>() : anchorsOf(forward_);
        const size_t blocksBefore = doc_.blocks;
        const auto t0 = Clock::now();
        if (kind == 0) {
            Document nd = loadDocument(doc_.path, next);
            doc_ = std::move(nd);
            docMtime_ = mtimeOf(doc_.path);
        } else if (kind == 1) {
            relayoutFull(doc_, next);
        } else {
            const double h = v_.extent(doc_);
            relayoutVisible(doc_, next, v_.scrollY - h, v_.scrollY + 2.0 * h);
        }
        lastReflowMs_ = msSince(t0);
        lo_ = next;
        updateHeadings();
        if (kind == 0) rebaseAnchor(doc_.view->doc, keep, keepText);
        if (const auto y = view::resolveScrollAnchor(doc_.view->doc, keep)) v_.scrollY = *y;
        v_.clamp(doc_);
        auto resolveAll = [&](const std::vector<view::ScrollAnchor>& as, std::vector<double>& out) {
            out.clear();
            for (const view::ScrollAnchor& a : as) {
                if (const auto y = view::resolveScrollAnchor(doc_.view->doc, a)) out.push_back(*y);
            }
        };
        resolveAll(histAnchors, history_);   // 読み直し（kind 0）は中身が変わるので消す
        resolveAll(fwdAnchors, forward_);
        // 位置（ブロック・段落・文字）は幅に依らないので、ブロックの並びが同じなら選択と検索の当たりはそのまま
        if (kind == 0 || doc_.blocks != blocksBefore) {
            marks_.selA.reset();
            marks_.selB.reset();
            if (!marks_.query.empty()) runSearch(false);
        }
        pendingFull_ = kind == 2;
        lastReflow_ = Clock::now();
        docDirty_ = true;
        touch();
    } catch (const std::exception& ex) {
        logError(std::string("mdyomu: ") + ex.what());
    }
}

void App::checkReflow() {
    if (!v_.reflow || !doc_.view || doc_.paged) return;
    // 横組みは窓の幅、縦組みは窓の高さに組み直す
    const float want = (doc_.vertical ? v_.height : v_.width) / v_.scale();
    if (std::abs(want - (doc_.vertical ? doc_.pageHeight : doc_.pageWidth)) <= 0.5f) return;
    LoadOptions next = lo_;
    next.widthPt = 0.0f;
    next.pageWidthPt = v_.width / v_.scale();
    next.pageHeightPt = v_.height / v_.scale();
    relayout(next, 2);
}

namespace {

/// URL のスキーム（小文字。無ければ空）。1 文字のもの（C: などのドライブ）はスキームとみなさない
std::string urlScheme(const std::string& href) {
    const size_t colon = href.find(':');
    if (colon == std::string::npos || colon < 2) return {};
    std::string s;
    for (size_t i = 0; i < colon; ++i) {
        const char c = href[i];
        const bool ok = std::isalpha(static_cast<unsigned char>(c)) ||
                        (i > 0 && (std::isdigit(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.'));
        if (!ok) return {};
        s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

} // namespace

void App::openLink(const std::string& href) {
    if (!href.empty() && href[0] == '#') {
        if (const auto y = view::anchorPosition(doc_.view->doc, href)) {
            jumpTo(*y);
        } else {
            logError("mdyomu: 文書内に無いリンク先: " + href);
        }
    } else if (!href.empty()) {
        // 文書は信頼できないものとして扱う。OS に渡す（SDL_OpenURL = Windows の ShellExecute）のは http / https / mailto
        // だけにする。それ以外（file:、スキームの無いパス、exe・bat、独自のプロトコル）を渡すとプログラムが起動しうる
        const std::string scheme = urlScheme(href);
        if (scheme == "http" || scheme == "https" || scheme == "mailto") {
            SDL_OpenURL(href.c_str());
            return;
        }
        // 相対パスの Markdown（同じフォルダの別の文書へのリンク）はここで開く。#以降は開いたあとで飛ぶ。
        // ネットワークのパス（\\host\share、//host）は触れない（Windows で SMB に繋ぎに行かない）
        const bool network = href.size() >= 2 && (href[0] == '/' || href[0] == '\\') && (href[1] == '/' || href[1] == '\\');
        if (scheme.empty() && !network && doc_.view) {
            const size_t hash = href.find('#');
            const std::string file = href.substr(0, hash);
            std::error_code ec;
            const fs::path dir = fs::u8path(doc_.path).parent_path();
            const fs::path joined = (dir / fs::u8path(file)).lexically_normal();
            // 途中のシンボリックリンクがネットワークを指すパスにも触れない（weakly_canonical や is_regular_file が SMB に繋ぎに行く）。
            // 文書自体が共有にあるとき（利用者が開いた）は、同じ共有の中のリンクは開く
            if (typeset::md::reachesNetwork(pathString(joined)) && !typeset::md::reachesNetwork(pathString(dir))) {
                notice_ = T("このリンクは開きません: ", "This link is not opened: ") + href;
                noticeUntil_ = Clock::now() + std::chrono::seconds(4);
                logError("mdyomu: ネットワークへのリンクは開かない: " + href);
                return;
            }
            const fs::path target = fs::weakly_canonical(joined, ec);
            if (!file.empty() && isDocumentFile(target) && fs::is_regular_file(target, ec)) {
                open(pathString(target));
                if (hash != std::string::npos && doc_.view) {
                    if (const auto y = view::anchorPosition(doc_.view->doc, href.substr(hash))) {
                        v_.scrollY = *y - 12.0;
                        v_.clamp(doc_);
                    }
                }
                return;
            }
        }
        notice_ = T("このリンクは開きません: ", "This link is not opened: ") + href;
        noticeUntil_ = Clock::now() + std::chrono::seconds(4);
        logError("mdyomu: 開かないリンク: " + href);
    }
}

void App::jumpTo(double y) {
    history_.push_back(v_.scrollY);
    forward_.clear();
    v_.scrollY = y - 12.0;
    v_.clamp(doc_);
    docDirty_ = true;
}

void App::updateHeadings() {
    headings_.clear();
    toc_ = json::array();
    if (!doc_.view) return;
    const page::ContinuousDocument& d = doc_.view->doc;
    for (size_t i = 0; i < d.headings.size(); ++i) {
        Heading h;
        h.title = text::utf16ToUtf8(d.headings[i].title);
        h.level = d.headings[i].level;
        if (const auto y = view::anchorPosition(d, "heading:" + std::to_string(i))) h.y = *y;
        toc_.push_back(json{{"t", h.title}, {"l", h.level}});
        headings_.push_back(std::move(h));
    }
}

int App::currentHeading() const {
    // 表示の上端から少し下（見出しへ飛んだときの余白 12pt ＋ α）までに始まった最後の見出し
    const double y = v_.scrollY + 24.0;
    int cur = -1;
    for (size_t i = 0; i < headings_.size(); ++i) {
        if (headings_[i].y <= y) cur = static_cast<int>(i);
        else break;
    }
    return cur;
}

void App::runSearch(bool keepCurrent) {
    if (!doc_.view) return;
    const view::TextPos from = keepCurrent && !marks_.hits.empty()
                                   ? marks_.hits[marks_.current].start
                                   : view::TextPos{view::blockAt(doc_.view->doc, v_.scrollY), 0, 0};
    marks_.hits = view::findText(doc_.view->doc, marks_.query, ignoreCase_);
    marks_.current = 0;
    for (size_t i = 0; i < marks_.hits.size(); ++i) {
        if (!(marks_.hits[i].start < from)) {
            marks_.current = i;
            break;
        }
    }
    revealHit(v_, doc_, marks_);
    docDirty_ = true;
}

void App::stepSearch(bool back) {
    if (marks_.hits.empty()) return;
    const size_t n = marks_.hits.size();
    marks_.current = back ? (marks_.current + n - 1) % n : (marks_.current + 1) % n;
    revealHit(v_, doc_, marks_);
    docDirty_ = true;
}

// 検索欄の大きさ（ui/main.tsx の FIND_* と同じ）
constexpr float kFindW = 400.0f, kFindH = 40.0f, kFindRowH = 44.0f, kFindMargin = 8.0f;
constexpr int kFindRows = 7, kFindListMax = 300;

SDL_FRect App::findRect() const {
    const size_t n = std::min<size_t>(marks_.hits.size(), kFindListMax);
    const float list = findList_ && n > 0 ? std::min<float>(static_cast<float>(n), kFindRows) * kFindRowH + 8.0f : 0.0f;
    const float w = std::min(kFindW, static_cast<float>(winW_) - 2.0f * kFindMargin);
    return SDL_FRect{static_cast<float>(winW_) - kFindMargin - w, kTopBar + kFindMargin, w, kFindH + list};
}

void App::openFind() {
    // 全部を選んだ状態で始まる（そのまま打てば置き換わる）
    if (doc_.table) {
        field_->Focus("filter", table_.Filter());
    } else {
        searching_ = true;
        field_->Focus("find", text::utf16ToUtf8(marks_.query));
    }
    touch();
}

bool App::keepFindFocus(float x, float y) const {
    const SDL_FPoint p{x, y};
    const SDL_FRect r = findRect();
    const SDL_FRect f{findField_.x - 9.0f, r.y, findField_.w + 18.0f, kFindH};
    return searching_ && !settingsOpen_ && field_->Focused("find") && SDL_PointInRectFloat(&p, &r) && !SDL_PointInRectFloat(&p, &f);
}

bool App::fieldEvent(const SDL_Event& e) {
    using Result = kzpocket::sdl::TextFieldInput::Result;
    const bool find = field_->Focused("find");
    const Result r = field_->HandleEvent(e);
    if (r == Result::Ignored) return false;
    touch();
    if (r == Result::Changed) {
        if (find) {
            marks_.query = text::utf8ToUtf16(field_->Text());
            runSearch(false);
            docDirty_ = true;
        } else {
            table_.SetFilter(field_->Text());
        }
    } else if (r == Result::Submit) {
        if (find) stepSearch((e.key.mod & SDL_KMOD_SHIFT) != 0);
        else field_->Blur();
    } else if (r == Result::Cancel) {
        if (find) {
            closeFind(true);
        } else {
            field_->Blur();
            table_.SetFilter("");
        }
    }
    return true;
}

void App::closeFind(bool clear) {
    searching_ = false;
    if (field_->Focused("find")) field_->Blur();
    if (clear) {
        marks_.query.clear();
        marks_.hits.clear();
    }
    docDirty_ = true;
    touch();
}

json App::findState() const {
    json list = json::array();
    if (findList_ && doc_.view) {
        // 当たりの前後を少しずつ見せる（同じ段落の中だけ）
        const auto& blocks = doc_.view->doc.blocks;
        for (size_t i = 0; i < marks_.hits.size() && i < static_cast<size_t>(kFindListMax); ++i) {
            const view::TextRange& h = marks_.hits[i];
            std::u16string pre, hit, post;
            if (h.start.block < blocks.size() && h.start.para < blocks[h.start.block].paragraphs.size()) {
                const auto& frag = blocks[h.start.block].paragraphs[h.start.para].frag;
                if (frag.text) {
                    const std::u16string& t = *frag.text;
                    const size_t a = std::min(h.start.ch, t.size());
                    const size_t b = h.end.block == h.start.block && h.end.para == h.start.para ? std::min(h.end.ch, t.size())
                                                                                              : t.size();
                    const size_t p0 = a > 14 ? a - 14 : 0;
                    pre = (p0 > 0 ? u"…" : u"") + t.substr(p0, a - p0);
                    hit = t.substr(a, b - a);
                    post = t.substr(b, std::min<size_t>(30, t.size() - b));
                    for (std::u16string* x : {&pre, &hit, &post}) {
                        for (char16_t& c : *x) {
                            if (c == u'\n' || c == u'\t') c = u' ';
                        }
                    }
                }
            }
            list.push_back(json{{"pre", text::utf16ToUtf8(pre)}, {"hit", text::utf16ToUtf8(hit)}, {"post", text::utf16ToUtf8(post)}});
        }
    }
    return json{{"open", searching_},
                {"query", text::utf16ToUtf8(marks_.query)},
                {"count", marks_.hits.size()},
                {"current", marks_.hits.empty() ? -1 : static_cast<int>(marks_.current)},
                {"list", findList_},
                {"items", list},
                {"ignoreCase", ignoreCase_}};
}

void App::copySelection() {
    if (!marks_.hasSelection()) return;
    const std::u16string t = view::selectedText(doc_.view->doc, *marks_.selA, *marks_.selB);
    SDL_SetClipboardText(text::utf16ToUtf8(t).c_str());
}

// ------------------------------------------------------------------------------
// 表示

void App::updateSize() {
    int pw = 0, ph = 0;
    if (win_) {
        SDL_GetWindowSizeInPixels(win_, &pw, &ph);
        pixelDensity_ = SDL_GetWindowPixelDensity(win_);
    } else {
        pw = surface_->w;
        ph = surface_->h;
        pixelDensity_ = 1.0f;
    }
    if (pixelDensity_ <= 0.0f) pixelDensity_ = 1.0f;
    // UI と本文の倍率は表示の倍率（Windows の 200% 表示、macOS の Retina とも。= 画素密度 × 内容の倍率）。
    // --no-dpi-scale は画素密度だけ（1 論理 px = 窓の 1 単位）、--scale N は N × 画素密度
    if (!win_) v_.density = 1.0f;
    else if (opt_.forceScale > 0.0f) v_.density = opt_.forceScale * pixelDensity_;
    else if (!opt_.dpiScale) v_.density = pixelDensity_;
    else v_.density = SDL_GetWindowDisplayScale(win_);
    if (v_.density <= 0.0f) v_.density = 1.0f;
    winW_ = static_cast<int>(std::lround(pw / v_.density));
    winH_ = static_cast<int>(std::lround(ph / v_.density));
    areaTop_ = std::round(kTopBar * v_.density);
    const int areaBottom = static_cast<int>(std::round(kBottomBar * v_.density));
    areaLeft_ = std::round(leftWidth() * v_.density);
    v_.width = std::max(1, pw - static_cast<int>(areaLeft_));
    v_.height = std::max(1, ph - static_cast<int>(areaTop_) - areaBottom);
    if (!docTex_ || docTexW_ != v_.width || docTexH_ != v_.height) {
        if (docTex_) SDL_DestroyTexture(docTex_);
        docTex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, v_.width, v_.height);
        docTexW_ = v_.width;
        docTexH_ = v_.height;
    }
    if (doc_.view) v_.clamp(doc_);
    table_.SetSize(static_cast<float>(winW_) - leftWidth(), static_cast<float>(winH_) - kTopBar - kTableBar - kBottomBar);
    docDirty_ = true;
    touch();
}

void App::setZoom(float z, float anchorX, float anchorY) {
    if (!doc_.view) return;
    // 行送り方向は表示の始端（縦組みは右端）から、直交する向きは文書の始端から測る
    const bool vert = doc_.vertical;
    const float along = vert ? v_.width - anchorX : anchorY, across = vert ? anchorY : anchorX;
    const double docS = v_.scrollY + along / v_.scale();
    const double docC = (across - v_.dx(doc_)) / v_.scale();
    v_.zoom = std::clamp(z, 0.1f, 8.0f);
    v_.scrollY = docS - along / v_.scale();
    v_.scrollX = docC - across / v_.scale();
    v_.clamp(doc_);
    docDirty_ = true;
    touch();
}

void App::scrollBy(double px, double pxX) {
    if (!doc_.view) return;
    v_.scrollY += px / v_.scale();
    v_.scrollX += pxX / v_.scale();
    v_.clamp(doc_);
    docDirty_ = true;
}

Point App::toDoc(float px, float py) const { return v_.toDoc(doc_, px - areaLeft_, py - areaTop_); }

App::ScrollBar App::scrollBar(bool along) const {
    ScrollBar b;
    if (!doc_.view) return b;
    b.maxScroll = along ? v_.maxScrollY(doc_) : v_.maxScrollX(doc_);
    if (b.maxScroll <= 0.0) return b;
    b.on = true;
    // 横組み: 読む向きは右端の縦のバー、直交は下端。縦組み: 読む向きは下端の横のバー（右が始め）、直交は右端
    b.horizontal = doc_.vertical == along;
    b.rtl = doc_.vertical && along;
    const float t = std::round(10.0f * v_.density);
    const float w = static_cast<float>(v_.width), h = static_cast<float>(v_.height);
    // 両方出るときは角を空ける
    const bool other = (along ? v_.maxScrollX(doc_) : v_.maxScrollY(doc_)) > 0.0;
    const float len = (b.horizontal ? w : h) - (other ? t : 0.0f);
    b.track = b.horizontal ? SDL_FRect{areaLeft_, areaTop_ + h - t, len, t} : SDL_FRect{areaLeft_ + w - t, areaTop_, t, len};
    const double view = (b.horizontal ? w : h) / v_.scale();
    const double total = view + b.maxScroll;
    const float thumbLen = std::max(std::round(24.0f * v_.density), static_cast<float>(len * view / total));
    const double pos = along ? v_.scrollY : v_.scrollX;
    float start = static_cast<float>((len - thumbLen) * pos / b.maxScroll);
    if (b.rtl) start = len - thumbLen - start;
    b.thumb = b.horizontal ? SDL_FRect{b.track.x + start, b.track.y, thumbLen, t} : SDL_FRect{b.track.x, b.track.y + start, t, thumbLen};
    return b;
}

int App::barAt(float px, float py) const {
    for (int k = 1; k <= 2; ++k) {
        const ScrollBar b = scrollBar(k == 1);
        if (b.on && px >= b.track.x && px < b.track.x + b.track.w && py >= b.track.y && py < b.track.y + b.track.h) return k;
    }
    return 0;
}

void App::dragBar(int bar, float px, float py) {
    const ScrollBar b = scrollBar(bar == 1);
    if (!b.on) return;
    const float len = b.horizontal ? b.track.w : b.track.h;
    const float thumbLen = b.horizontal ? b.thumb.w : b.thumb.h;
    if (len <= thumbLen) return;
    float start = (b.horizontal ? px - b.track.x : py - b.track.y) - barGrab_;
    start = std::clamp(start, 0.0f, len - thumbLen);
    if (b.rtl) start = len - thumbLen - start;
    const double target = b.maxScroll * start / (len - thumbLen);
    if (bar == 1) v_.scrollY = target;
    else v_.scrollX = target;
    v_.clamp(doc_);
    docDirty_ = true;
}

void App::drawScrollBars() {
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
    for (int k = 1; k <= 2; ++k) {
        const ScrollBar b = scrollBar(k == 1);
        if (!b.on) continue;
        const bool hot = barDrag_ == k || barHover_ == k;
        SDL_SetRenderDrawColor(ren_, 0x80, 0x80, 0x80, hot ? 0x30 : 0x18);   // 溝（どの配色でも見えるように灰の半透明）
        SDL_RenderFillRect(ren_, &b.track);
        const float m = std::round(2.0f * v_.density);   // つまみは溝より少し細く
        const SDL_FRect th = b.horizontal ? SDL_FRect{b.thumb.x, b.thumb.y + m, b.thumb.w, b.thumb.h - 2 * m}
                                          : SDL_FRect{b.thumb.x + m, b.thumb.y, b.thumb.w - 2 * m, b.thumb.h};
        SDL_SetRenderDrawColor(ren_, 0x64, 0x74, 0x8B, hot ? 0xD0 : 0x90);
        SDL_RenderFillRect(ren_, &th);
    }
}

void App::openHelp(bool show) {
    if (show == helpOpen_) return;
    if (show) {
        settingsOpen_ = false;
        if (pdfOpen_) openPdf(false);
        const fs::path manual = fs::current_path() / "data" / (lang_ == "ja" ? "manual.ja.md" : "manual.en.md");
        std::error_code ec;
        if (!fs::exists(manual, ec)) {
            notice_ = T("使い方の文書がありません: ", "The manual is missing: ") + pathString(manual);
            noticeUntil_ = Clock::now() + std::chrono::seconds(5);
            touch();
            return;
        }
        // 読んでいた文書をそのまま取っておく（戻すときに組み直さない）
        savedDoc_ = std::move(doc_);
        doc_ = Document{};
        savedY_ = v_.scrollY;
        savedX_ = v_.scrollX;
        savedHistory_ = history_;
        savedForward_ = forward_;
        savedEncoding_ = lo_.textEncoding;
        savedTableHeader_ = lo_.tableHeader;
        savedLayoutGen_ = layoutGen_;
        savedPlace_ = table_.CurrentPlace();
        openingHelp_ = true;
        const bool ok = open(pathString(manual));
        openingHelp_ = false;
        if (ok) {
            helpOpen_ = true;
            return;
        }
        show = false;   // 開けなければ読んでいた文書へ戻す
    }
    helpOpen_ = false;
    if (!savedDoc_.opened()) return;
    if (tiles_) tiles_->idle();
    doc_ = std::move(savedDoc_);
    savedDoc_ = Document{};
    lo_.textEncoding = savedEncoding_;
    lo_.tableHeader = savedTableHeader_;
    history_ = savedHistory_;
    forward_ = savedForward_;
    showTable(savedPlace_);
    marks_.clear();
    // 使い方を見ているあいだに設定で組み直したら、読んでいた文書も今の設定で組み直す（位置は割合で保つ）
    if (layoutGen_ != savedLayoutGen_) {
        const double frac = doc_.contentHeight > 0.0 ? savedY_ / doc_.contentHeight : 0.0;
        relayout(lo_, 0);
        savedY_ = frac * doc_.contentHeight;
    }
    updateHeadings();
    v_.scrollY = savedY_;
    v_.scrollX = savedX_;
    v_.clamp(doc_);
    if (win_) SDL_SetWindowTitle(win_, ("mdyomu — " + doc_.fileName()).c_str());
    if (tiles_) tiles_->setDesk(doc_.paged ? 0xFFC4C9D0u : 0xFFFFFFFFu);
    docMtime_ = mtimeOf(doc_.path);
    refreshFiles();
    docDirty_ = true;
    touch();
}

void App::openPdf(bool show) {
    if (show == pdfOpen_) return;
    if (show && helpOpen_) openHelp(false);   // 書き出すのは読んでいた文書
    if (show && doc_.table) {
        notice_ = T("表は PDF に書き出せません", "Tables cannot be exported to PDF");
        noticeUntil_ = Clock::now() + std::chrono::seconds(4);
        touch();
        return;
    }
    settingsOpen_ = false;
    if (show) pdfZoom_ = v_.zoom;
    pdfOpen_ = show;
    updateSize();
    applySettings(true);   // ページ表示にする・戻す（ページが窓に収まるように縮める）
    if (!show && pdfZoom_ > 0.0f) setZoom(pdfZoom_, 0.0f, 0.0f);   // 閉じたら開く前の拡大率に戻す
}

bool App::inDocArea(float x, float y) const {
    if (settingsOpen_ || doc_.table) return false;   // 表は UI が描く
    if (searching_) {
        const SDL_FRect f = findRect();
        if (x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h) return false;
    }
    return y >= kTopBar && y < winH_ - kBottomBar && x >= leftWidth();
}

void App::composeDocument() {
    if (doc_.view) {
        tiles_->setParams(doc_.view, v_.width, v_.height, v_.scale(), v_.dx(doc_), doc_.vertical);
        last_ = doc_.vertical ? tiles_->compose(v_.devLeft(), v_.width, buf_) : tiles_->compose(v_.devTop(), v_.height, buf_);
        drawMarks(buf_, v_, doc_, marks_);
    } else {
        buf_.assign(static_cast<size_t>(v_.width) * v_.height, 0xFFF0F0F0u);
    }
    SDL_UpdateTexture(docTex_, nullptr, buf_.data(), v_.width * 4);
    docDirty_ = false;
}

json App::uiState() const {
    std::string status;
    if (!notice_.empty() && Clock::now() < noticeUntil_) {
        status = notice_;
    } else if (!searching_ && !marks_.query.empty() && !doc_.table) {
        status = T("検索: ", "Find: ") + text::utf16ToUtf8(marks_.query) + " — " +
                 (marks_.hits.empty() ? std::string(T("当たり無し", "No matches"))
                                      : std::to_string(marks_.current + 1) + " / " + std::to_string(marks_.hits.size()));
    } else if (!hoverHref_.empty()) {
        status = hoverHref_;
    } else if (lastReflowMs_ >= 0.0) {
        char b[128];
        std::snprintf(b, sizeof(b), "%s %.0f ms", doc_.table ? T("読み込み", "Loaded in") : doc_.interim ? T("見えている所を組み直し", "Laid out visible part") : T("組版", "Layout"), lastReflowMs_);
        status = b;
    }
    // ページ表示で見ている段のページ（見開きなら 2 つ。1 始まり）
    int pageNo = 0, pageLast = 0;
    if (doc_.view && doc_.paged && !doc_.rowFirstPage.empty()) {
        // 表示の始端から 3 割の所の段。ただし段（ページ）が小さく見えているときは始端の段の半ばまで
        const auto& blocks = doc_.view->doc.blocks;
        const size_t first = std::min(view::blockAt(doc_.view->doc, v_.scrollY), blocks.size() - 1);
        const double probe = std::min(v_.scrollY + v_.extent(doc_) * 0.3, blocks[first].top + blocks[first].height * 0.5);
        const size_t row = std::min(view::blockAt(doc_.view->doc, std::max(v_.scrollY, probe)),
                                    doc_.rowFirstPage.size() - 1);
        pageNo = doc_.rowFirstPage[row] + 1;
        pageLast = row + 1 < doc_.rowFirstPage.size() ? doc_.rowFirstPage[row + 1] : doc_.pageCount;
    }
    int progress = 0;
    if (doc_.view) {
        const double maxY = v_.maxScrollY(doc_);
        progress = maxY > 0.0 ? static_cast<int>(std::lround(v_.scrollY / maxY * 100.0)) : 100;
    }
    return json{{"width", winW_},
                {"height", winH_},
                {"top", kTopBar},
                {"bottom", kBottomBar},
                {"title", doc_.opened() ? doc_.fileName() + ((doc_.text || doc_.table) && !doc_.encoding.empty() ? "（" + doc_.encoding + "）" : std::string())
                                    : std::string(T("（ファイルを開いてください）", "(Open a file)"))},
                {"zoom", static_cast<int>(std::lround(v_.zoom * 100.0f))},
                {"reflow", v_.reflow},
                {"canBack", !history_.empty()},
                {"canForward", !forward_.empty()},
                {"sidebar", sidebar_},
                {"sidebarWidth", kSidebar},
                {"toc", toc_},
                {"tab", lib_.tab},
                {"folder", lib_.label()},
                {"files", files_},
                {"recent", lib_.recentJson()},
                {"current", currentHeading()},
                {"progress", progress},
                {"status", status},
                {"lang", lang_},
                {"theme", lib_.settings.theme},
                {"settingsOpen", settingsOpen_},
                {"pdfOpen", pdfOpen_},
                {"helpOpen", helpOpen_},
                {"pdfPanelWidth", kPdfPanel},
                {"settingsTab", settingsTab_},
                {"settingsPath", lib_.prefFile().empty() ? std::string() : pathString(lib_.prefFile())},
                {"version", MDYOMU_VERSION},
                {"dpiLocked", dpiLocked()},
                {"find", findState()},
                {"paged", doc_.paged},
                {"page", pageNo},
                {"pageLast", pageLast},
                {"spread", lib_.settings.spread},
                {"spreadCover", lib_.settings.spreadCover},
                {"spreadActive", doc_.spread},
                {"pages", doc_.pageCount},
                {"settings", lib_.settings.toJson()},
                {"text", doc_.view && doc_.text},
                {"encoding", doc_.encoding},
                {"textEncoding", lo_.textEncoding},
                {"field", json::parse(field_->StateJson())},
                {"table", json::parse(table_.StateJson())},
                {"tableHeader", lo_.tableHeader}};
}

void App::handleCommand(const json& c) {
    const std::string type = c.value("type", "");
    if (debug_) SDL_Log("mdyomu: command %s", c.dump().c_str());
    if (type == "open") {
        static const SDL_DialogFileFilter filters[] = {{"Markdown / Text / CSV", "md;markdown;mdown;mkd;txt;csv;tsv"}, {"Index (JSON)", "json;jsonc"}, {"All files", "*"}};
        SDL_ShowOpenFileDialog(&onOpenDialog, nullptr, win_, filters, 3, nullptr, false);
    } else if (type == "openFolder") {
        SDL_ShowOpenFolderDialog(&onFolderDialog, nullptr, win_,
                                 lib_.folder().empty() ? nullptr : pathString(lib_.folder()).c_str(), false);
    } else if (type == "tab") {
        lib_.tab = c.value("value", "toc") == "files" ? "files" : "toc";
        lib_.save();
    } else if (type == "file") {
        const int i = c.value("index", -1);
        if (i >= 0) {
            const fs::path p = lib_.activate(static_cast<size_t>(i));
            if (!p.empty()) open(pathString(p));
            refreshFiles();
        }
    } else if (type == "recent") {
        const int i = c.value("index", -1);
        if (i >= 0 && i < static_cast<int>(lib_.recents().size())) open(pathString(lib_.recents()[i]));
    } else if (type == "reload") {
        relayout(lo_, 0);
    } else if (type == "toc") {
        const int i = c.value("index", -1);
        if (i >= 0 && i < static_cast<int>(headings_.size())) jumpTo(headings_[i].y);
    } else if (type == "sidebar") {
        sidebar_ = !sidebar_;
        updateSize();
    } else if (type == "forward") {
        if (!forward_.empty()) {
            history_.push_back(v_.scrollY);
            v_.scrollY = forward_.back();
            forward_.pop_back();
            v_.clamp(doc_);
            docDirty_ = true;
        }
    } else if (type == "back") {
        if (!history_.empty()) {
            forward_.push_back(v_.scrollY);
            v_.scrollY = history_.back();
            history_.pop_back();
            v_.clamp(doc_);
            docDirty_ = true;
        }
    } else if (type == "zoom") {
        const int step = c.value("step", 0);
        const float z = step > 0 ? v_.zoom * 1.25f : step < 0 ? v_.zoom / 1.25f : 1.0f;
        setZoom(z, v_.width * 0.5f, 0.0f);
    } else if (type == "view") {
        lib_.settings.view = lib_.settings.view == "page" ? "scroll" : "page";
        lib_.save();
        applySettings(true);
    } else if (type == "spread") {
        lib_.settings.spread = !lib_.settings.spread;
        lib_.save();
        applySettings(true);
    } else if (type == "pdf") {
        openPdf(c.value("open", !pdfOpen_));
    } else if (type == "help") {
        openHelp(c.value("open", !helpOpen_));
    } else if (type == "exportPdf" || type == "pdfSave") {
        if (doc_.view) {
            static const SDL_DialogFileFilter pdf[] = {{"PDF", "pdf"}};
            fs::path def = fs::u8path(doc_.path);
            def.replace_extension(".pdf");
            SDL_ShowSaveFileDialog(&onSaveDialog, nullptr, win_, pdf, 1, pathString(def).c_str());
        }
    } else if (type == "find") {
        if (c.value("open", true)) openFind();
        else closeFind(c.value("clear", true));
    } else if (type == "field") {
        const std::string name = c.value("name", ""), event = c.value("event", "");
        const std::vector<float> b = c.value("box", std::vector<float>());
        if (b.size() != 4 || !(name == "find" ? searching_ : name == "filter" && doc_.table)) return;
        const kzpocket::sdl::TextFieldInput::Box box{b[0], b[1], b[2], b[3]};
        if (name == "find") findField_ = SDL_FRect{b[0], b[1], b[2], b[3]};
        const float x = c.value("x", 0.0f);
        if (event == "press") field_->Press(name, name == "find" ? text::utf16ToUtf8(marks_.query) : table_.Filter(), box, x);
        else if (event == "drag") field_->Drag(x);
        else field_->SetBox(name, box);
    } else if (type == "table") {
        // 行が押された。Shift なら前に選んだ行から広げる
        const int i = c.value("index", -1);
        if (i >= 0) table_.SelectRow(static_cast<size_t>(i), (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
    } else if (type == "tableClear") {
        if (field_->Focused("filter")) field_->Blur();
        table_.SetFilter("");
    } else if (type == "tableHeader") {
        if (doc_.table) {
            LoadOptions next = lo_;
            next.tableHeader = !next.tableHeader;
            relayout(next, 0);
        }
    } else if (type == "findStep") {
        stepSearch(c.value("back", false));
    } else if (type == "findHit") {
        const int i = c.value("index", -1);
        if (i >= 0 && i < static_cast<int>(marks_.hits.size())) {
            marks_.current = static_cast<size_t>(i);
            revealHit(v_, doc_, marks_);
            docDirty_ = true;
        }
    } else if (type == "findList") {
        findList_ = !findList_;
    } else if (type == "findCase") {
        ignoreCase_ = !ignoreCase_;
        if (!marks_.query.empty()) runSearch(true);
    } else if (type == "settings") {
        settingsOpen_ = c.contains("open") ? c.value("open", false) : !settingsOpen_;
        hoverHref_.clear();
    } else if (type == "settingsTab") {
        const std::string t = c.value("tab", "");
        if (t == "view" || t == "page" || t == "text" || t == "system") settingsTab_ = t;
    } else if (type == "set") {
        // 設定を 1 つ変える: {key, value}
        Settings& st = lib_.settings;
        const std::string key = c.value("key", "");
        const json v = c.value("value", json());
        bool doc = false;
        if (key == "lang" && v.is_string()) st.lang = v.get<std::string>();
        else if (key == "theme" && v.is_string()) st.theme = v.get<std::string>();
        else if (key == "font" && v.is_string()) { st.font = v.get<std::string>(); doc = true; }
        else if (key == "view" && v.is_string()) { st.view = v.get<std::string>(); doc = true; }
        else if (key == "writing" && v.is_string()) { st.writing = v.get<std::string>(); doc = true; }
        else if (key == "paper" && v.is_string()) { st.paper = v.get<std::string>(); doc = true; }
        else if (key == "spread" && v.is_string()) {
            // single / cover（1 ページ目は単独）/ pair（1 ページ目から組）
            const std::string m = v.get<std::string>();
            st.spread = m != "single";
            if (m == "cover" || m == "pair") st.spreadCover = m == "cover";
            doc = true;
        }
        else if (key == "size" && v.is_number()) { st.size = v.get<double>(); doc = true; }
        else if (key == "lineHeight" && v.is_number()) { st.lineHeight = v.get<double>(); doc = true; }
        else if (key == "pageWriting" && v.is_string()) { st.pageWriting = v.get<std::string>(); doc = true; }
        else if (key == "pageFont" && v.is_string()) { st.pageFont = v.get<std::string>(); doc = true; }
        else if (key == "pageSize" && v.is_number()) { st.pageSize = v.get<double>(); doc = true; }
        else if (key == "pageLineHeight" && v.is_number()) { st.pageLineHeight = v.get<double>(); doc = true; }
        else if (key == "textFormat" && v.is_string()) { st.textFormat = v.get<std::string>(); doc = true; }
        else if (key == "textWriting" && v.is_string()) { st.textWriting = v.get<std::string>(); doc = true; }
        else if (key == "margin" && v.is_number()) { st.margin = v.get<int>(); doc = true; }
        else if (key == "columns" && v.is_number()) { st.columns = v.get<int>(); doc = true; }
        else if (key == "header" && v.is_string()) { st.header = v.get<std::string>(); doc = true; }
        else if (key == "folio" && v.is_string()) { st.folio = v.get<std::string>(); doc = true; }
        else if (key == "autoEnglish" && v.is_boolean()) { st.autoEnglish = v.get<bool>(); doc = true; }
        else if (key == "verticalQuotes" && v.is_boolean()) { st.verticalQuotes = v.get<bool>(); doc = true; }
        else if (key == "tcyDigits" && v.is_number()) { st.tcyDigits = v.get<int>(); doc = true; }
        else if (key == "uprightCapitals" && v.is_number()) { st.uprightCapitals = v.get<int>(); doc = true; }
        else if (key == "dpiScale" && v.is_boolean() && !dpiLocked()) {
            st.dpiScale = v.get<bool>();
            opt_.dpiScale = st.dpiScale;
            updateSize();
            checkReflow();
        }
        else if (key == "reset") {
            // すべての設定を既定に戻す（最近使ったもの・フォルダは残す）。拡大率と左の欄も戻す
            st = lib_.defaults;
            if (!dpiLocked()) opt_.dpiScale = st.dpiScale;
            v_.zoom = st.zoom;
            sidebar_ = st.sidebar;
            lo_.textEncoding = "auto";
            updateSize();
            doc = true;
        }
        else if (key == "textEncoding" && v.is_string()) {
            // 文書ごと（設定には残さない）
            const std::string e = v.get<std::string>();
            for (const char* a : {"auto", "utf-8", "shift_jis", "utf-16le", "utf-16be"})
                if (e == a) lo_.textEncoding = e;
            doc = true;
        }
        st.fromJson(st.toJson());   // 範囲外・知らない値を戻す
        lib_.save();
        applySettings(doc);
        if (doc_.table && (key == "textEncoding" || key == "reset")) relayout(lo_, 0);
    } else if (type == "reflow" && !doc_.table) {
        v_.reflow = !v_.reflow;
        if (!v_.reflow) {
            LoadOptions next = lo_;
            next.pageWidthPt = 0.0f;
            next.pageHeightPt = 0.0f;
            relayout(next, 1);
        }
        docDirty_ = true;
    }
    touch();
}

void App::frame() {
    if (docDirty_) {
        checkReflow();
        composeDocument();
    }
    // UI: 状態を送って 1 フレーム進め、届いた操作を処理する
    if (ui_->setState(uiState())) touch();
    const bool docPointer = dragging_ || table_.Dragging() || barDrag_ != 0 || (!uiPress_ && inDocArea(mouseX_, mouseY_));
    ui_->setPointer(docPointer ? -1.0f : mouseX_, docPointer ? -1.0f : mouseY_, uiPress_);
    ui_->tick();
    json cmd;
    while (ui_->receive(cmd)) handleCommand(cmd);
    if (settingsOpen_ && field_->Focused()) field_->Blur();
    if (field_->Update(v_.density / pixelDensity_)) touch();   // 欄の外が押された
    if (docDirty_) {
        checkReflow();
        composeDocument();
        ui_->setState(uiState());
    }

    SDL_SetRenderDrawColor(ren_, 0xE2, 0xE8, 0xF0, 0xFF);
    SDL_RenderClear(ren_);
    const SDL_FRect dst{areaLeft_, areaTop_, static_cast<float>(v_.width), static_cast<float>(v_.height)};
    SDL_RenderTexture(ren_, docTex_, nullptr, &dst);
    drawScrollBars();
    ui_->draw(v_.density);
    SDL_RenderPresent(ren_);
}

void App::handleEvent(const SDL_Event& e) {
    if (e.type == g_openEvent) {
        auto* path = static_cast<std::string*>(e.user.data1);
        if (e.user.code == 3) {
            scanDone();
            return;
        }
        if (e.user.code == 1) openFolder(*path);
        else if (e.user.code == 2) savePdf(*path);
        else openAny(*path);
        delete path;
        return;
    }
    if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_TEXT_EDITING) {
        if (!settingsOpen_ && fieldEvent(e)) return;
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !keepFindFocus(uiX(e.button.x), uiX(e.button.y))) {
        field_->HandleEvent(e);
    }
    switch (e.type) {
    case SDL_EVENT_QUIT: running_ = false; break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: updateSize(); break;
    case SDL_EVENT_WINDOW_EXPOSED: touch(); break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        mouseX_ = mouseY_ = -1.0f;
        barHover_ = 0;
        touch();
        break;
    case SDL_EVENT_DROP_FILE:
        if (e.drop.data) openAny(e.drop.data);
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        touch();
        if (tableAt(uiX(e.wheel.mouse_x), uiX(e.wheel.mouse_y))) {
            const bool side = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
            table_.ScrollBy((side ? -e.wheel.y : e.wheel.x) * 100.0, side ? 0.0 : -e.wheel.y * 100.0);
            break;
        }
        if (!inDocArea(uiX(e.wheel.mouse_x), uiX(e.wheel.mouse_y))) {
            ui_->addScroll(-e.wheel.x * 40.0f, -e.wheel.y * 40.0f);
            break;
        }
        const SDL_Keymod mod = SDL_GetModState();
        if (mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) {   // Mac は ⌘ でも
            setZoom(v_.zoom * std::pow(1.1f, e.wheel.y), e.wheel.mouse_x * pixelDensity_ - areaLeft_,
                    e.wheel.mouse_y * pixelDensity_ - areaTop_);
        } else if (mod & SDL_KMOD_SHIFT) {
            scrollBy(0.0, -e.wheel.y * 120.0 * v_.density);
        } else if (doc_.vertical) {
            // 縦組み: ホイールの下は読み進める（左へ）。横のホイールは右へ回すと戻る
            scrollBy((-e.wheel.y - e.wheel.x) * 120.0 * v_.density);
        } else {
            scrollBy(-e.wheel.y * 120.0 * v_.density, e.wheel.x * 120.0 * v_.density);
        }
        if (dragging_ && doc_.view) {
            if (const auto p = view::hitText(doc_.view->doc, toDoc(mouseX_ * v_.density, mouseY_ * v_.density))) {
                marks_.selB = p;
            }
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        if (e.button.button != SDL_BUTTON_LEFT) break;
        mouseX_ = uiX(e.button.x);
        mouseY_ = uiX(e.button.y);
        if (debug_) SDL_Log("mdyomu: down %.1f,%.1f -> ui %.1f,%.1f", e.button.x, e.button.y, mouseX_, mouseY_);
        touch();
        if (tableAt(mouseX_, mouseY_) && table_.PressBar(mouseX_ - leftWidth(), mouseY_ - kTopBar - kTableBar)) break;
        if (!inDocArea(mouseX_, mouseY_) || !doc_.view) {
            uiPress_ = true;
            break;
        }
        downX_ = e.button.x * pixelDensity_;
        downY_ = e.button.y * pixelDensity_;
        if (const int k = barAt(downX_, downY_)) {
            // つまみを掴めば引く。溝を押したら 1 画面ずつその向きへ（押した所につまみが来るまで続けはしない）
            const ScrollBar b = scrollBar(k == 1);
            const float at = b.horizontal ? downX_ - b.track.x : downY_ - b.track.y;
            const float t0 = b.horizontal ? b.thumb.x - b.track.x : b.thumb.y - b.track.y;
            const float tl = b.horizontal ? b.thumb.w : b.thumb.h;
            if (at >= t0 && at < t0 + tl) {
                barDrag_ = k;
                barGrab_ = at - t0;
            } else {
                const bool before = at < t0;   // 溝の始めの側（rtl なら右が始めなので向きを返す）
                const bool forward = b.rtl ? before : !before;
                const double page = (b.horizontal ? v_.width : v_.height) * 0.9;
                if (k == 1) scrollBy(forward ? page : -page);
                else scrollBy(0.0, forward ? page : -page);
            }
            docDirty_ = true;
            break;
        }
        const Point p = toDoc(downX_, downY_);
        const auto link = view::linkAt(doc_.view->doc, p);
        downHref_ = link ? link->href : std::string();
        const auto pos = view::hitText(doc_.view->doc, p);
        if ((SDL_GetModState() & SDL_KMOD_SHIFT) && marks_.selA) {
            marks_.selB = pos;   // Shift+クリックで選択を広げる
        } else {
            marks_.selA = pos;
            marks_.selB = pos;
        }
        dragging_ = true;
        docDirty_ = true;
        break;
    }
    case SDL_EVENT_MOUSE_MOTION: {
        mouseX_ = uiX(e.motion.x);
        mouseY_ = uiX(e.motion.y);
        const float mx = e.motion.x * pixelDensity_, my = e.motion.y * pixelDensity_;
        if (barDrag_) {
            dragBar(barDrag_, mx, my);
            break;
        }
        if (table_.Dragging()) {
            table_.DragBar(mouseX_ - leftWidth(), mouseY_ - kTopBar - kTableBar);
            touch();
            break;
        }
        if (const int k = (!dragging_ && !uiPress_ && inDocArea(mouseX_, mouseY_)) ? barAt(mx, my) : 0; k != barHover_) {
            barHover_ = k;
            touch();
        }
        if (barHover_ && !dragging_) {
            SDL_SetCursor(arrow_);
            break;
        }
        if (dragging_) {
            if (const auto pos = view::hitText(doc_.view->doc, toDoc(mx, my))) marks_.selB = pos;
            // 本文の端より外へ引いたらスクロールする（横組みは上下、縦組みは左右。左が先）
            if (doc_.vertical) {
                const float rel = mx - areaLeft_;
                if (rel < 0.0f) scrollBy(-rel);
                else if (rel > v_.width) scrollBy(v_.width - rel);
            } else {
                const float rel = my - areaTop_;
                if (rel < 0.0f) scrollBy(rel);
                else if (rel > v_.height) scrollBy(rel - v_.height);
            }
            docDirty_ = true;
        } else if (!uiPress_ && inDocArea(mouseX_, mouseY_) && doc_.view) {
            const auto link = view::linkAt(doc_.view->doc, toDoc(mx, my));
            const std::string href = link ? link->href : std::string();
            SDL_SetCursor(href.empty() ? ibeam_ : hand_);
            if (href != hoverHref_) {
                hoverHref_ = href;
                touch();
            }
        } else {
            SDL_SetCursor(arrow_);
            if (!hoverHref_.empty()) hoverHref_.clear();
            touch();   // UI のホバー
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        if (e.button.button != SDL_BUTTON_LEFT) break;
        touch();
        if (uiPress_) {
            uiPress_ = false;
            break;
        }
        if (barDrag_) {
            barDrag_ = 0;
            break;
        }
        if (table_.Dragging()) {
            table_.ReleaseBar();
            break;
        }
        if (!dragging_) break;
        dragging_ = false;
        const float ux = e.button.x * pixelDensity_, uy = e.button.y * pixelDensity_;
        const bool moved = std::hypot(ux - downX_, uy - downY_) > 4.0f * v_.density;
        if (!moved && !downHref_.empty()) {
            marks_.selA.reset();
            marks_.selB.reset();
            openLink(downHref_);
        }
        docDirty_ = true;
        break;
    }
    case SDL_EVENT_KEY_DOWN: {
        touch();
        const SDL_Keycode k = e.key.key;
        const SDL_Keymod mod = e.key.mod;
        const bool ctrl = (mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0, shift = (mod & SDL_KMOD_SHIFT) != 0;
        const double page = v_.along(doc_) * 0.9;
        const double step = 60.0 * v_.density;
        const bool vert = doc_.vertical;
        if (k == SDLK_F1) {
            openHelp(!helpOpen_);
            break;
        }
        if (settingsOpen_) {
            if (k == SDLK_ESCAPE || (ctrl && k == SDLK_COMMA)) settingsOpen_ = false;
            else if (ctrl && k == SDLK_Q) running_ = false;
            break;
        }
        if (ctrl && k == SDLK_COMMA) {
            settingsOpen_ = true;
            break;
        }
        if (searching_ && k == SDLK_ESCAPE) {
            closeFind(true);
            break;
        }
        if (searching_ && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) {
            stepSearch(shift);
            break;
        }
        if (doc_.table) {
            if (table_.HandleKey(e.key)) break;
            if (ctrl && k == SDLK_C) {
                if (table_.HasSelection()) SDL_SetClipboardText(table_.SelectedText().c_str());
                break;
            }
            if (ctrl && k == SDLK_A) {
                table_.SelectAll();
                break;
            }
            if (k == SDLK_ESCAPE) {
                table_.ClearSelection();
                break;
            }
        }
        if (ctrl && k == SDLK_F) {
            openFind();
        } else if (ctrl && k == SDLK_O) {
            handleCommand(json{{"type", shift ? "openFolder" : "open"}});
        } else if (k == SDLK_F3) {
            stepSearch(shift);
        } else if (ctrl && k == SDLK_C) {
            copySelection();
        } else if (ctrl && k == SDLK_A && doc_.view) {
            marks_.selA = view::documentStart(doc_.view->doc);
            marks_.selB = view::documentEnd(doc_.view->doc);
            docDirty_ = true;
        } else if (k == SDLK_ESCAPE && pdfOpen_) {
            openPdf(false);
        } else if (k == SDLK_ESCAPE && helpOpen_) {
            openHelp(false);
        } else if (k == SDLK_ESCAPE) {
            if (marks_.hasSelection()) {
                marks_.selA.reset();
                marks_.selB.reset();
                docDirty_ = true;
            }
        } else if (ctrl && k == SDLK_Q) {
            running_ = false;
        } else if ((mod & SDL_KMOD_ALT) && k == SDLK_RIGHT) {
            handleCommand(json{{"type", "forward"}});
        } else if (ctrl && k == SDLK_B) {
            handleCommand(json{{"type", "sidebar"}});
        } else if (k == SDLK_BACKSPACE || ((mod & SDL_KMOD_ALT) && k == SDLK_LEFT)) {
            handleCommand(json{{"type", "back"}});
        } else if (k == SDLK_DOWN) vert ? scrollBy(0.0, step) : scrollBy(step);
        else if (k == SDLK_UP) vert ? scrollBy(0.0, -step) : scrollBy(-step);
        else if (k == SDLK_RIGHT) vert ? scrollBy(-step) : scrollBy(0.0, step);   // 縦組みは左が先
        else if (k == SDLK_LEFT) vert ? scrollBy(step) : scrollBy(0.0, -step);
        else if (k == SDLK_PAGEDOWN || k == SDLK_SPACE) scrollBy(page);
        else if (k == SDLK_PAGEUP) scrollBy(-page);
        else if (k == SDLK_HOME) { v_.scrollY = 0.0; docDirty_ = true; }
        else if (k == SDLK_END && doc_.view) { v_.scrollY = v_.maxScrollY(doc_); docDirty_ = true; }
        else if (k == SDLK_EQUALS || k == SDLK_PLUS || k == SDLK_KP_PLUS) handleCommand(json{{"type", "zoom"}, {"step", 1}});
        else if (k == SDLK_MINUS || k == SDLK_KP_MINUS) handleCommand(json{{"type", "zoom"}, {"step", -1}});
        else if (k == SDLK_0 || k == SDLK_KP_0) handleCommand(json{{"type", "zoom"}, {"step", 0}});
        else if (k == SDLK_M) handleCommand(json{{"type", "reflow"}});
        else if (k == SDLK_F5 || (ctrl && k == SDLK_R)) handleCommand(json{{"type", "reload"}});
        break;
    }
    default: break;
    }
}

bool App::saveSnapshot(const std::string& path) {
    SDL_Surface* s = SDL_RenderReadPixels(ren_, nullptr);
    if (!s) return false;
    SDL_Surface* c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_ARGB8888);
    SDL_DestroySurface(s);
    if (!c) return false;
    backend::Bitmap bmp;
    bmp.width = c->w;
    bmp.height = c->h;
    bmp.argb.resize(static_cast<size_t>(c->w) * c->h);
    for (int y = 0; y < c->h; ++y) {
        std::memcpy(bmp.argb.data() + static_cast<size_t>(y) * c->w, static_cast<const uint8_t*>(c->pixels) + y * c->pitch,
                    static_cast<size_t>(c->w) * 4);
    }
    SDL_DestroySurface(c);
    return backend::savePng(bmp, path);
}

void App::applySettings(bool relayoutDoc) {
    const Settings& st = lib_.settings;
    // 言語: auto は OS の優先言語の先頭が日本語なら日本語、ほかは英語
    std::string lang = st.lang;
    if (lang == "auto") {
        lang = "en";
        int n = 0;
        if (SDL_Locale** locs = SDL_GetPreferredLocales(&n)) {
            if (n > 0 && locs[0] && locs[0]->language && std::string(locs[0]->language) == "ja") lang = "ja";
            SDL_free(locs);
        }
    }
    lang_ = lang;
    if (tiles_) tiles_->setTheme(st.theme == "dark" ? 2 : st.theme == "sepia" ? 1 : 0);
    // 組版の設定: コマンドラインの上書きの上に設定を足す（「文書のまま」は足さない）
    md::Value ov = baseOverrides_;
    // 本文の設定（連続表示とページ表示で別）
    auto body = [](md::Value& m, double size, double lineHeight, const std::string& font, const std::string& writing) {
        if (size > 0.0) m.set("size", md::Value::makeNumber(size));
        if (lineHeight > 0.0) m.set("line_height", md::Value::makeNumber(lineHeight));
        if (font != "auto") {
            md::Value list = md::Value::makeList();
            list.list.push_back(md::Value::makeString(font));
            m.set("font_body", list);
        }
        // 縦書きは連続表示でも縦に組む（横へ送る）
        if (writing != "auto") m.set("writing", md::Value::makeString(writing));
    };
    md::Value sov = md::Value::makeMap();
    body(sov, st.size, st.lineHeight, st.font, st.writing);
    lo_.scrollOverrides = sov;
    // テキスト（.txt）の組み方（Markdown には効かない）
    ov.set("latin_language", md::Value::makeString(st.autoEnglish ? "en" : ""));
    ov.set("vertical_quotes", md::Value::makeBool(st.verticalQuotes));
    ov.set("tcy_digits", md::Value::makeNumber(st.tcyDigits));
    ov.set("upright_capitals", md::Value::makeNumber(st.uprightCapitals));
    lo_.overrides = ov;
    // ページ表示: 判型のページを縦に並べる
    lo_.paged = st.view == "page" || pdfOpen_;   // PDF の欄を出しているあいだはページで見せる
    lo_.spread = st.spread;
    lo_.spreadCover = st.spreadCover;
    md::Value pov = md::Value::makeMap();
    body(pov, st.pageSize, st.pageLineHeight, st.pageFont, st.pageWriting);
    if (st.paper != "auto") pov.set("paper", md::Value::makeString(st.paper));
    if (st.margin > 0) pov.set("margin", md::Value::makeNumber(st.margin));
    if (st.columns > 0) pov.set("columns", md::Value::makeNumber(st.columns));
    // 柱は題名（無ければファイル名）、ノンブルは「ページ / 総ページ」。しないなら柱は空・ノンブルは null で消す
    if (st.header == "on") pov.set("header", md::Value::makeString("{title}"));
    else if (st.header == "off") pov.set("header", md::Value::makeString(""));   // null は「決めない」（題名に戻る）
    if (st.folio == "on") pov.set("footer", md::Value::makeString("{page} / {pages}"));
    else if (st.folio == "off") pov.set("footer", md::Value());
    lo_.pageOverrides = pov;
    lo_.headerFileName = st.header == "on";
    lo_.textFormat = st.textFormat;
    lo_.textWriting = st.textWriting;
    const bool wasPaged = doc_.paged;
    const bool wasVertical = doc_.vertical;
    const float oldWidth = doc_.vertical ? doc_.pageHeight : doc_.pageWidth;
    if (relayoutDoc && doc_.view) {
        relayout(lo_, 0);
        ++layoutGen_;
    }
    // ページで組んだかで机の色を決める
    if (tiles_) tiles_->setDesk((doc_.view ? doc_.paged : lo_.paged) ? 0xFFC4C9D0u : 0xFFFFFFFFu);
    // ページ表示に切り替えた・見開きや判型で広くなったら、窓の幅に収まるまで縮める
    const float newWidth = doc_.vertical ? doc_.pageHeight : doc_.pageWidth;
    if (doc_.paged && (!wasPaged || wasVertical != doc_.vertical || newWidth > oldWidth + 0.5f)) fitPageWidth();
    docDirty_ = true;
    touch();
}

void App::fitPageWidth() {
    // ページの並ぶ向きと直交する向き（縦に並べるなら幅、縦組みを横に並べるなら高さ）を窓に収める
    const int room = v_.across(doc_);
    if (!doc_.view || !doc_.paged || room <= 0) return;
    const float need = (doc_.vertical ? doc_.pageHeight : doc_.pageWidth) * v_.scale();
    if (need > room) setZoom(v_.zoom * room / need, 0.0f, 0.0f);
}

void App::savePdf(std::string path) {
    if (!doc_.view || path.empty()) return;
    if (fs::u8path(path).extension().empty()) path += ".pdf";
    const auto t0 = Clock::now();
    const std::string err = exportPdf(doc_.path, lo_, path);
    if (err.empty()) {
        char b[64];
        std::snprintf(b, sizeof(b), " (%.0f ms)", msSince(t0));
        notice_ = T("PDF に書き出しました: ", "Exported PDF: ") + pathString(fs::u8path(path).filename()) + b;
    } else {
        logError("mdyomu: " + err);
        notice_ = T("PDF に書き出せませんでした: ", "Could not export PDF: ") + err;
    }
    noticeUntil_ = Clock::now() + std::chrono::seconds(5);
    touch();
}

int App::run() {
    // 裏の走査が終わったらメインのループを起こす（SDL を初期化する前なら何もしない。スナップショットは waitScan で待つ）
    lib_.onScanDone = [] {
        if (!g_openEvent) return;
        SDL_Event e{};
        e.type = g_openEvent;
        e.user.code = 3;
        SDL_PushEvent(&e);
    };
    const bool snapshot = !opt_.snapshot.empty();
    v_.zoom = opt_.zoom;
    v_.reflow = opt_.reflow;
    init(snapshot);
    updateSize();
    lib_.defaults = lib_.settings = opt_.defaults;
    if (!snapshot) {
        // 前回の状態（最近使ったもの・フォルダ・タブ・設定）。スナップショットでは読まない（毎回同じ絵にする）
        if (!opt_.prefDir.empty()) {
            std::error_code ec;
            fs::create_directories(fs::u8path(opt_.prefDir), ec);
            lib_.load(fs::u8path(opt_.prefDir));
        } else if (char* pref = SDL_GetPrefPath("wamsoft", "mdyomu")) {
            lib_.load(fs::u8path(pref));
            SDL_free(pref);
        }
    }
    if (opt_.zoom == 1.0f) v_.zoom = lib_.settings.zoom;   // コマンドラインの --zoom が先
    sidebar_ = lib_.settings.sidebar;
    if (!dpiLocked()) opt_.dpiScale = lib_.settings.dpiScale;
    updateSize();
    if (!opt_.lang.empty()) lib_.settings.lang = opt_.lang;
    if (!opt_.theme.empty()) lib_.settings.theme = opt_.theme;
    if (opt_.page) lib_.settings.view = "page";
    if (opt_.spread) lib_.settings.spread = true;
    if (opt_.spreadPair) lib_.settings.spreadCover = false;
    baseOverrides_ = opt_.load.overrides;
    // --setting はスナップショットだけ（設定ファイルを読まない・書かないので、保存された設定を変えない）
    for (const auto& [key, text] : snapshot ? opt_.settings : decltype(opt_.settings){}) {
        // 値は数・真偽・文字列のどれか（設定のダイアログが送るものと同じ形）
        json v = json::parse(text, nullptr, false);
        if (v.is_discarded() || !(v.is_number() || v.is_boolean())) v = text;
        handleCommand(json{{"type", "set"}, {"key", key}, {"value", v}});
    }
    applySettings(false);
    // 既定の文書（ようこそ）は UI の言語に合わせる
    if (opt_.welcome && lang_ == "en") {
        const fs::path en = fs::u8path(opt_.input).parent_path() / "welcome.en.md";
        std::error_code ec;
        if (fs::exists(en, ec)) opt_.input = pathString(en);
    }
    if (!opt_.folder.empty()) {
        const fs::path src = fs::u8path(opt_.folder);
        if (!(isIndexFile(src) && !fs::is_directory(src) ? lib_.setIndex(src) : lib_.setFolder(src))) {
            logError("mdyomu: 開けない: " + opt_.folder);
            if (snapshot) return 1;
        }
        lib_.tab = "files";
        newFolder_ = true;
        if (snapshot) {   // スナップショットは一覧が出るまで待つ（毎回同じ絵にする）
            lib_.waitScan();
            scanDone();
        }
        if (opt_.input.empty()) {
            const fs::path first = lib_.firstDocument();
            if (!first.empty()) opt_.input = pathString(first);
            else pendingFirstDoc_ = true;
        }
    }
    // スナップショットで文書が開けなければ失敗で終わる（スクリプトが終了コードで気づけるように）
    if (!opt_.input.empty() && !open(opt_.input) && snapshot) return 1;
    refreshFiles();
    if (!opt_.find.empty() && doc_.table) {
        table_.SetFilter(opt_.find);
    } else if (!opt_.find.empty()) {
        marks_.query = text::utf8ToUtf16(opt_.find);
        findList_ = opt_.findList;
        openFind();
        runSearch(false);
    }

    if (opt_.panel == "pdf") openPdf(true);
    else if (opt_.panel == "help") openHelp(true);
    if (!opt_.settingsTab.empty()) {
        handleCommand(json{{"type", "settingsTab"}, {"tab", opt_.settingsTab}});
        settingsOpen_ = true;
    }
    if (snapshot) {
        if (doc_.view && opt_.scroll > 0.0) {
            v_.scrollY = opt_.scroll;
            v_.clamp(doc_);
            docDirty_ = true;
        }
        if (doc_.table) table_.ScrollBy(0.0, opt_.scroll);
        // UI が状態を受けて組み上がるまで何フレームか回す
        for (int i = 0; i < 10; ++i) frame();
        if (!saveSnapshot(opt_.snapshot)) throw std::runtime_error("cannot write " + opt_.snapshot);
        std::printf("%s\n", opt_.snapshot.c_str());
        return 0;
    }

    while (running_) {
        SDL_Event e;
        if (docDirty_ || animating()) {
            while (SDL_PollEvent(&e)) handleEvent(e);
        } else if (pendingFull_) {
            const double remaining = kSettleMs - msSince(lastReflow_);
            if (remaining <= 0.0) {
                relayout(lo_, 1);   // 落ち着いたので全文を組む
                continue;
            }
            if (SDL_WaitEventTimeout(&e, static_cast<Sint32>(std::ceil(remaining)))) {
                handleEvent(e);
                while (SDL_PollEvent(&e)) handleEvent(e);
            }
        } else {
            // 何もしていなければイベントを待つ。文書の更新を見るため kPollMs ごとに起きる
            const double remaining = std::max(1.0, kPollMs - msSince(lastPoll_));
            if (SDL_WaitEventTimeout(&e, static_cast<Sint32>(std::ceil(remaining)))) {
                handleEvent(e);
                while (SDL_PollEvent(&e)) handleEvent(e);
            }
        }
        if (!running_) break;
        if (msSince(lastPoll_) >= kPollMs) poll();
        if (pendingFull_ && msSince(lastReflow_) >= kSettleMs) relayout(lo_, 1);   // 幅が落ち着いたので全文を組む
        if (docDirty_ || animating()) frame();
    }
    // 拡大率と左の欄は終わるときに残す
    lib_.settings.zoom = v_.zoom;
    lib_.settings.sidebar = sidebar_;
    lib_.save();
    return 0;
}

} // namespace

int runApp(const AppOptions& options) {
    App app(options);
    return app.run();
}

} // namespace mdyomu
