#pragma once
// フォルダの Markdown の一覧（木）と、最近使ったもの・前回の状態の保存
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace mdyomu {

/// フォルダの中の 1 項目（木を深さ優先に並べたもの）
struct FileEntry {
    std::string name;            ///< 表示名（UTF-8）
    std::filesystem::path path;  ///< 絶対パス
    int depth = 0;               ///< フォルダの直下が 0
    bool dir = false;
};

/// 表示の設定（state.json の "settings" に保存する）
struct Settings {
    std::string lang = "auto";   ///< UI の言語: auto（OS に従う）/ ja / en
    std::string theme = "light"; ///< light / sepia / dark
    std::string font = "auto";   ///< 本文の書体: auto（文書のまま）/ serif / sans
    std::string view = "scroll"; ///< 表示: scroll（連続。窓の幅で組む）/ page（ページ単位）
    std::string writing = "auto";///< ページ表示の書字方向: auto（文書のまま）/ horizontal / vertical
    bool spread = false;         ///< ページ表示を見開きにする（縦置きの判型のとき）
    bool spreadCover = true;     ///< 見開きで 1 ページ目を単独にする（false なら 1 ページ目から組にする）
    std::string paper = "auto";  ///< ページ表示の判型: auto（文書のまま）/ A4 / A5 / B6 / 文庫
    double size = 0.0;           ///< 本文の文字の大きさ（pt。0 = 文書のまま）
    double lineHeight = 0.0;     ///< 行の高さ（文字の大きさに対する比。0 = 文書のまま）
    float zoom = 1.0f;           ///< 拡大率
    bool sidebar = true;         ///< 左の欄を出す

    nlohmann::json toJson() const;
    void fromJson(const nlohmann::json& j);
};

class Library {
public:
    /// 前回の状態（最近使ったもの・フォルダ・タブ）を読む。prefDir が空なら読まない・書かない（スナップショット）
    void load(const std::filesystem::path& prefDir);
    void save() const;

    /// フォルダを開いて走査する。開けなければ false
    bool setFolder(const std::filesystem::path& dir);
    const std::filesystem::path& folder() const { return folder_; }
    /// 走査し直す（畳んだフォルダは畳んだまま）。一覧が変わったら true
    bool rescan();

    /// 表示する項目（畳んだフォルダの中を除く）
    std::vector<const FileEntry*> visible() const;
    /// 表示している i 番目がフォルダなら開閉する。ファイルならそのパスを返す
    std::filesystem::path activate(size_t visibleIndex);
    /// UI へ送る一覧: [{n, d, dir, open, cur}]
    nlohmann::json filesJson(const std::filesystem::path& current) const;
    /// フォルダの中で最初に開く文書（README / index / 最初のファイル）。無ければ空
    std::filesystem::path firstDocument() const;

    void addRecent(const std::filesystem::path& file);
    const std::vector<std::filesystem::path>& recents() const { return recents_; }
    /// UI へ送る最近使ったもの: [{n, p}]（名前と置き場所）
    nlohmann::json recentJson() const;

    std::string tab = "toc";     ///< 左の欄のタブ（"toc" / "files"）
    Settings settings;
    bool loaded = false;         ///< 前回の状態を読めた（設定の zoom・sidebar を使う）

private:
    void scanDir(const std::filesystem::path& dir, int depth, std::vector<FileEntry>& out, size_t& budget) const;

    std::filesystem::path prefFile_;
    std::filesystem::path folder_;
    std::vector<FileEntry> entries_;
    std::set<std::filesystem::path> collapsed_;
    std::vector<std::filesystem::path> recents_;
};

/// Markdown として開くファイルか（拡張子）
bool isMarkdownFile(const std::filesystem::path& p);

} // namespace mdyomu
