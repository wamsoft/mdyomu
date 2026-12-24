#pragma once
// フォルダの Markdown の一覧（木）か、インデックス（文書を並べた JSON）の一覧と、最近使ったもの・前回の状態の保存
#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

namespace mdyomu {

/// フォルダの中の 1 項目（木を深さ優先に並べたもの）
struct FileEntry {
    std::string name;            ///< 表示名（UTF-8）
    std::filesystem::path path;  ///< 絶対パス
    int depth = 0;               ///< フォルダの直下が 0
    bool dir = false;            ///< フォルダかグループ（開閉できる）
    std::string key;             ///< 開閉を覚える鍵（dir のとき。フォルダはパス、グループはインデックスの中の位置と名前）
    bool open = true;            ///< 始めから開いておくか（dir のとき）

    bool operator==(const FileEntry& o) const {
        return name == o.name && path == o.path && depth == o.depth && dir == o.dir && key == o.key && open == o.open;
    }
};

/// 表示の設定（既定から変えた項目を state.json の "settings" に保存する）
struct Settings {
    std::string lang = "auto";   ///< UI の言語: auto（OS に従う）/ ja / en
    std::string theme = "light"; ///< light / sepia / dark
    std::string font = "auto";   ///< 本文の書体: auto（文書のまま）/ serif / sans
    std::string view = "scroll"; ///< 表示: scroll（連続。窓の幅で組む）/ page（ページ単位）
    // 本文の設定は連続表示とページ表示で別に持つ（size・lineHeight・font・writing は連続表示、page* はページ表示と PDF）
    std::string writing = "auto";///< 書字方向: auto（文書のまま）/ horizontal / vertical
    bool spread = false;         ///< ページ表示を見開きにする（縦置きの判型のとき）
    bool spreadCover = true;     ///< 見開きで 1 ページ目を単独にする（false なら 1 ページ目から組にする）
    std::string paper = "auto";  ///< ページ表示の判型: auto（文書のまま）/ A4 / A5 / B5 / B6 / 文庫 / 新書
    int margin = 0;              ///< ページ表示の余白（mm。四方とも。0 = 文書のまま）
    std::string pageWriting = "auto";  ///< ページ表示の書字方向（writing と同じ値）
    std::string pageFont = "auto";     ///< ページ表示の本文の書体（font と同じ値）
    double pageSize = 0.0;             ///< ページ表示の文字の大きさ（pt。0 = 文書のまま）
    double pageLineHeight = 0.0;       ///< ページ表示の行の高さ（0 = 文書のまま）
    int columns = 0;             ///< ページ表示の段数（1〜3。0 = 文書のまま）
    std::string header = "auto"; ///< 柱（題名。無ければファイル名）: auto（文書のまま）/ on / off
    std::string folio = "auto";  ///< ノンブル: auto（文書のまま）/ on / off
    double size = 0.0;           ///< 本文の文字の大きさ（pt。0 = 文書のまま）
    double lineHeight = 0.0;     ///< 行の高さ（文字の大きさに対する比。0 = 文書のまま）
    std::string textFormat = "text";       ///< .txt の読み方: text（ルビ・傍点などの記法を読む）/ plain（そのまま）
    std::string textWriting = "vertical";  ///< .txt の書字方向: vertical / horizontal
    bool autoEnglish = true;     ///< .txt: 英字の続きを英語として組む
    bool verticalQuotes = true;  ///< .txt の縦書き: 和文の “ ” を 〝 〟 で組む
    int tcyDigits = 2;           ///< .txt の縦書き: この桁数までの半角数字を縦中横にする（0〜4）
    int uprightCapitals = 0;     ///< .txt の縦書き: この字数までの大文字の略語を立てる（0〜6）
    bool dpiScale = true;        ///< OS の表示の倍率に合わせる（--no-dpi-scale・--scale があればそちら）
    float zoom = 1.0f;           ///< 拡大率
    bool sidebar = true;         ///< 左の欄を出す

    nlohmann::json toJson() const;
    /// j にある項目を読む。型の違う値・知らない値は読まず、範囲の外の数は端に寄せる
    void fromJson(const nlohmann::json& j);
    /// base と違う項目だけ
    nlohmann::json changesFrom(const Settings& base) const;
};

/// 設定の既定。組み込みの既定に、config（実行ファイルの隣の mdyomu.json）の "defaults" を重ねる。
/// 知らない項目・使えない値は飛ばして warnings に入れる
Settings settingsDefaults(const std::filesystem::path& config, std::vector<std::string>& warnings);

class Library {
public:
    Library() = default;
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    ~Library();

    /// 前回の状態（最近使ったもの・フォルダ・タブ）を読む。prefDir が空なら読まない・書かない（スナップショット）
    void load(const std::filesystem::path& prefDir);
    void save() const;
    /// 設定ファイル（state.json）のパス。読み書きしないときは空
    const std::filesystem::path& prefFile() const { return prefFile_; }

    /// フォルダを開いて、裏で走査を始める（一覧は applyScan で入る）。開けなければ false
    bool setFolder(const std::filesystem::path& dir);
    /// インデックス（文書を並べた JSON。書式は README）を開いて、裏で読み始める。ファイルが無ければ false
    bool setIndex(const std::filesystem::path& file);
    /// 開いているフォルダ（インデックスならそのファイルのあるフォルダ）
    const std::filesystem::path& folder() const { return folder_; }
    /// 開いているインデックス（フォルダを開いているときは空）
    const std::filesystem::path& index() const { return index_; }
    /// 左の欄に出す名前（フォルダの名前か、インデックスの title）。何も開いていなければ空
    std::string label() const;
    /// インデックスで読み飛ばした所（"items[1]: …"）。無ければ空
    const std::vector<std::string>& warnings() const { return warnings_; }
    /// 裏で走査し直す（畳んだフォルダは畳んだまま）。走査中なら何もしない
    void startScan();
    bool scanning() const { return busy_; }
    /// 走査が終わるまで待つ（スナップショット）
    void waitScan();
    /// 終わった走査の結果を一覧に入れる（メインのスレッドで）。一覧が変わったら true
    bool applyScan();
    /// 一覧が上限で打ち切られた（大きなフォルダ）
    bool truncated() const { return truncated_; }
    /// 直前の走査にかかった時間（ms。走査し直す間隔を決める）
    double lastScanMs() const { return lastScanMs_; }
    /// 走査が終わったときに裏のスレッドから呼ぶ（メインのループを起こす）
    std::function<void()> onScanDone;

    /// 表示する項目（畳んだフォルダの中を除く）
    std::vector<const FileEntry*> visible() const;
    /// 表示している i 番目がフォルダなら開閉する。ファイルならそのパスを返す
    std::filesystem::path activate(size_t visibleIndex);
    /// UI へ送る一覧: [{n, d, dir, open, cur}]
    nlohmann::json filesJson(const std::filesystem::path& current) const;
    /// 最初に開く文書。フォルダは README / index / 最初のファイル、インデックスは見えている最初のファイル。無ければ空
    std::filesystem::path firstDocument() const;

    void addRecent(const std::filesystem::path& file);
    const std::vector<std::filesystem::path>& recents() const { return recents_; }
    /// UI へ送る最近使ったもの: [{n, p}]（名前と置き場所）
    nlohmann::json recentJson() const;

    std::string tab = "toc";     ///< 左の欄のタブ（"toc" / "files"）
    Settings defaults;           ///< 設定の既定（load の前に入れる）
    Settings settings;           ///< 今の設定。既定と違う項目だけを保存する

private:
    struct ScanBudget;
    struct ScanOptions;
    struct IndexReader;
    /// 走査の結果（裏のスレッドで作り、applyScan で一覧に入れる）
    struct ScanResult {
        std::filesystem::path folder, index;   ///< 何を走査したか
        std::vector<FileEntry> entries;
        std::string title;                     ///< インデックスの title
        std::vector<std::string> warnings;
        bool failed = false;                   ///< インデックスそのものが読めない（前の一覧を残す）
        bool truncated = false;
        double ms = 0.0;
    };
    static void scanTree(const std::filesystem::path& root, const ScanOptions& opt, std::vector<FileEntry>& out, ScanBudget& b);
    static void scanIndex(ScanResult& r, ScanBudget& b);
    void setSource(const std::filesystem::path& folder, const std::filesystem::path& index);
    bool isOpen(const FileEntry& e) const;
    void stopScan();

    std::filesystem::path prefFile_;
    std::filesystem::path folder_;
    std::filesystem::path index_;
    std::string title_;
    std::vector<std::string> warnings_;
    std::vector<FileEntry> entries_;
    bool truncated_ = false;
    double lastScanMs_ = 0.0;

    // 裏の走査（フォルダが大きいと何秒もかかるので、UI のスレッドでは走らせない）
    std::thread worker_;
    std::atomic<bool> busy_{false};
    std::atomic<bool> cancel_{false};
    std::mutex m_;
    bool ready_ = false;                 ///< 結果がある（m_ で守る。以下も）
    ScanResult res_;
    std::map<std::string, bool> openState_;   ///< 手で開け閉めしたもの（鍵 → 開いているか）
    std::vector<std::filesystem::path> recents_;
};

/// Markdown として開くファイルか（拡張子）
bool isMarkdownFile(const std::filesystem::path& p);
/// プレーンテキスト（.txt。ルビ・傍点・青空文庫の注記を読む）
bool isTextFile(const std::filesystem::path& p);
/// 表として開くファイルか（.csv / .tsv）
bool isTableFile(const std::filesystem::path& p);
/// 一覧に出す文書（Markdown とテキストと表）
bool isDocumentFile(const std::filesystem::path& p);
/// インデックスとして開くファイルか（.json / .jsonc）
bool isIndexFile(const std::filesystem::path& p);

} // namespace mdyomu
