#include "library.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <deque>
#include <functional>
#include <fstream>
#include <iterator>
#include <type_traits>
#include <utility>

#include "document.hpp"

namespace mdyomu {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr int kMaxDepth = 8;           // これより深いフォルダは見ない
constexpr size_t kMaxEntries = 5000;   // 一覧の項目の上限
constexpr size_t kMaxVisits = 20000;   // 見るフォルダの中身の上限（Markdown の少ない大きなフォルダを全部歩かないように）
constexpr size_t kMaxRecents = 20;
constexpr int kMaxGroupDepth = 16;     // インデックスのグループの入れ子の上限
constexpr size_t kMaxWarnings = 100;   // 覚えておく警告の上限
constexpr std::uintmax_t kMaxIndexBytes = 4 * 1024 * 1024;   // これより大きい JSON はインデックスとして読まない

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool skipDir(const std::string& name) {
    if (name.empty() || name[0] == '.' || name[0] == '$') return true;
    static const char* const kSkip[] = {"node_modules", "build", "__pycache__", "venv", "site-packages",
                                        // OS とアプリのデータ（ホームフォルダを開いたとき）
                                        "Library", "AppData", "System Volume Information"};
    for (const char* s : kSkip) {
        if (name == s) return true;
    }
    // macOS のパッケージ（Finder では 1 つのファイルに見えるフォルダ）
    const std::string l = lower(name);
    for (const char* ext : {".app", ".bundle", ".framework", ".photoslibrary", ".musiclibrary", ".xcodeproj", ".xcassets"}) {
        const size_t n = std::char_traits<char>::length(ext);
        if (l.size() > n && l.compare(l.size() - n, n, ext) == 0) return true;
    }
    return false;
}

/// JSON のコメント（// と /* */）と末尾のカンマを空白にする（行と桁は変えない。エラーの位置がずれないように）
std::string stripJsonComments(std::string s) {
    size_t comma = std::string::npos;   // 直前の意味のある字がカンマなら、その位置
    for (size_t i = 0; i < s.size();) {
        const char c = s[i];
        if (c == '"') {
            comma = std::string::npos;
            for (++i; i < s.size() && s[i] != '"'; ++i) {
                if (s[i] == '\\') ++i;
            }
            ++i;
        } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n') s[i++] = ' ';
        } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            const size_t e = s.find("*/", i + 2);
            if (e == std::string::npos) return s;   // 閉じていないコメントはそのまま（読むときに誤りになる）
            for (; i < e + 2; ++i) {
                if (s[i] != '\n') s[i] = ' ';
            }
        } else {
            if (c == ',') {
                comma = i;
            } else if ((c == ']' || c == '}') && comma != std::string::npos) {
                s[comma] = ' ';
                comma = std::string::npos;
            } else if (!std::isspace(static_cast<unsigned char>(c))) {
                comma = std::string::npos;
            }
            ++i;
        }
    }
    return s;
}

} // namespace

bool isMarkdownFile(const fs::path& p) {
    const std::string ext = lower(pathString(p.extension()));
    return ext == ".md" || ext == ".markdown" || ext == ".mdown" || ext == ".mkd";
}

bool isTextFile(const fs::path& p) { return lower(pathString(p.extension())) == ".txt"; }

bool isTableFile(const fs::path& p) {
    const std::string ext = lower(pathString(p.extension()));
    return ext == ".csv" || ext == ".tsv";
}

bool isDocumentFile(const fs::path& p) { return isMarkdownFile(p) || isTextFile(p) || isTableFile(p); }

bool isIndexFile(const fs::path& p) {
    const std::string ext = lower(pathString(p.extension()));
    return ext == ".json" || ext == ".jsonc";
}

json Settings::toJson() const {
    return json{{"lang", lang}, {"theme", theme}, {"font", font}, {"view", view}, {"writing", writing}, {"paper", paper}, {"spread", spread}, {"spreadCover", spreadCover},
                {"pageWriting", pageWriting}, {"pageFont", pageFont}, {"pageSize", pageSize}, {"pageLineHeight", pageLineHeight},
                {"margin", margin}, {"columns", columns}, {"header", header}, {"folio", folio},
                {"size", size},
                {"lineHeight", lineHeight}, {"zoom", zoom}, {"sidebar", sidebar},
                {"textFormat", textFormat}, {"textWriting", textWriting}, {"autoEnglish", autoEnglish},
                {"verticalQuotes", verticalQuotes}, {"tcyDigits", tcyDigits}, {"uprightCapitals", uprightCapitals},
                {"dpiScale", dpiScale}};
}

void Settings::fromJson(const json& j) {
    if (!j.is_object()) return;
    // 型の違う値・知らない値は読まない（壊れた設定ファイルで落ちない）。範囲の外の数は端に寄せる
    auto pick = [&](const char* key, std::string& v, std::initializer_list<const char*> allowed) {
        const auto it = j.find(key);
        if (it == j.end() || !it->is_string()) return;
        const std::string s = it->get<std::string>();
        for (const char* a : allowed) {
            if (s == a) v = s;
        }
    };
    auto num = [&](const char* key, auto& v, double lo, double hi) {
        const auto it = j.find(key);
        if (it != j.end() && it->is_number()) v = static_cast<std::decay_t<decltype(v)>>(std::clamp(it->get<double>(), lo, hi));
    };
    auto flag = [&](const char* key, bool& v) {
        const auto it = j.find(key);
        if (it != j.end() && it->is_boolean()) v = it->get<bool>();
    };
    pick("lang", lang, {"auto", "ja", "en"});
    pick("theme", theme, {"light", "sepia", "dark"});
    pick("font", font, {"auto", "serif", "sans"});
    pick("view", view, {"scroll", "page"});
    pick("writing", writing, {"auto", "horizontal", "vertical"});
    pick("pageWriting", pageWriting, {"auto", "horizontal", "vertical"});
    pick("pageFont", pageFont, {"auto", "serif", "sans"});
    pick("paper", paper, {"auto", "A4", "A5", "B5", "B6", "文庫", "新書"});
    pick("header", header, {"auto", "on", "off"});
    pick("folio", folio, {"auto", "on", "off"});
    pick("textFormat", textFormat, {"text", "plain"});
    pick("textWriting", textWriting, {"vertical", "horizontal"});
    num("size", size, 0.0, 40.0);
    num("lineHeight", lineHeight, 0.0, 4.0);
    num("pageSize", pageSize, 0.0, 40.0);
    num("pageLineHeight", pageLineHeight, 0.0, 4.0);
    num("zoom", zoom, 0.25, 8.0);
    num("margin", margin, 0, 50);
    num("columns", columns, 0, 3);
    num("tcyDigits", tcyDigits, 0, 4);
    num("uprightCapitals", uprightCapitals, 0, 6);
    flag("sidebar", sidebar);
    flag("spread", spread);
    flag("spreadCover", spreadCover);
    flag("autoEnglish", autoEnglish);
    flag("verticalQuotes", verticalQuotes);
    flag("dpiScale", dpiScale);
}

json Settings::changesFrom(const Settings& base) const {
    const json mine = toJson(), b = base.toJson();
    json out = json::object();
    for (const auto& [key, v] : mine.items()) {
        if (v != b[key]) out[key] = v;
    }
    return out;
}

Settings settingsDefaults(const fs::path& config, std::vector<std::string>& warnings) {
    Settings st;
    std::error_code ec;
    if (config.empty() || !fs::exists(config, ec)) return st;
    try {
        std::ifstream in(config, std::ios::binary);
        if (!in) throw std::runtime_error("開けません");
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const json j = json::parse(stripJsonComments(text));   // BOM は parse が読み飛ばす
        const auto it = j.find("defaults");
        if (it == j.end()) return st;
        if (!it->is_object()) throw std::runtime_error("\"defaults\" は { } で書きます");
        const json known = st.toJson();
        for (const auto& [key, v] : it->items()) {
            if (!known.contains(key)) {
                warnings.push_back("\"defaults\" の \"" + key + "\" は無い設定です");
                continue;
            }
            // 1 つずつ入れてみて、書いたとおりの値にならなければ（型・範囲・知らない値）使わない
            Settings next = st;
            next.fromJson(json{{key, v}});
            const json got = next.toJson()[key];
            const bool same = got.is_number() && v.is_number() ? std::abs(got.get<double>() - v.get<double>()) < 1e-6 : got == v;
            if (same) st = next;
            else warnings.push_back("\"defaults\" の \"" + key + "\" に使えない値です: " + v.dump(-1, ' ', false, json::error_handler_t::replace));
        }
    } catch (const std::exception& ex) {
        warnings.push_back(ex.what());
    }
    return st;
}

namespace {

/// 全部の項目を書き出していた頃の設定（settingsVersion が無い）から、変えてある項目だけを残す。
/// 触っていない項目と見分けが付かないので、組み込みの既定と同じ値は触っていないものとして扱う
json changedOnly(json old) {
    if (!old.is_object()) return json::object();
    // 本文の設定を分ける前の設定ファイルは、連続表示の本文の設定をページ表示にも使う
    for (const auto& [page, scroll] : {std::pair{"pageWriting", "writing"}, {"pageFont", "font"}, {"pageSize", "size"}, {"pageLineHeight", "lineHeight"}}) {
        if (!old.contains(page) && old.contains(scroll)) old[page] = old[scroll];
    }
    Settings st;
    st.fromJson(old);
    return st.changesFrom(Settings{});
}

} // namespace

void Library::load(const fs::path& prefDir) {
    settings = defaults;
    if (prefDir.empty()) return;
    prefFile_ = prefDir / "state.json";
    std::ifstream in(prefFile_, std::ios::binary);
    if (!in) return;
    try {
        const json j = json::parse(in);
        for (const auto& r : j.value("recent", json::array())) {
            if (r.is_string()) recents_.push_back(fs::u8path(r.get<std::string>()));
        }
        tab = j.value("tab", tab);
        if (const auto it = j.find("settings"); it != j.end()) {
            settings.fromJson(j.contains("settingsVersion") ? *it : changedOnly(*it));
        }
        const std::string folder = j.value("folder", ""), index = j.value("index", "");
        std::error_code ec;
        if (!index.empty() && fs::is_regular_file(fs::u8path(index), ec)) setIndex(fs::u8path(index));
        else if (!folder.empty() && fs::is_directory(fs::u8path(folder), ec)) setFolder(fs::u8path(folder));
    } catch (const std::exception& ex) {
        logError(std::string("mdyomu: ") + pathString(prefFile_) + ": " + ex.what());
    }
}

void Library::save() const {
    if (prefFile_.empty()) return;
    json j;
    j["recent"] = json::array();
    for (const fs::path& r : recents_) j["recent"].push_back(pathString(r));
    j["folder"] = folder_.empty() || !index_.empty() ? std::string() : pathString(folder_);
    j["index"] = index_.empty() ? std::string() : pathString(index_);
    j["tab"] = tab;
    // 既定から変えた項目だけを書く（残りは、あとで変わった既定に従う）
    j["settings"] = settings.changesFrom(defaults);
    j["settingsVersion"] = 2;
    // 書きかけで落ちても前の状態が残るよう、別の名前に書いてから置き換える
    fs::path tmp = prefFile_;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out << j.dump(2) << "\n";
        if (!out) return;
    }
    std::error_code ec;
    fs::rename(tmp, prefFile_, ec);
    if (ec) fs::remove(tmp, ec);
}

bool Library::setFolder(const fs::path& dir) {
    std::error_code ec;
    const fs::path abs = fs::weakly_canonical(fs::absolute(dir, ec), ec);
    if (!fs::is_directory(abs, ec)) return false;
    setSource(abs, {});
    return true;
}

bool Library::setIndex(const fs::path& file) {
    std::error_code ec;
    const fs::path abs = fs::weakly_canonical(fs::absolute(file, ec), ec);
    if (!fs::is_regular_file(abs, ec)) return false;
    setSource(abs.parent_path(), abs);
    return true;
}

void Library::setSource(const fs::path& folder, const fs::path& index) {
    stopScan();
    if (folder != folder_ || index != index_) openState_.clear();
    folder_ = folder;
    index_ = index;
    title_.clear();
    warnings_.clear();
    entries_.clear();
    truncated_ = false;
    lastScanMs_ = 0.0;
    startScan();
}

std::string Library::label() const {
    if (folder_.empty()) return std::string();
    if (!index_.empty()) return title_.empty() ? pathString(index_.filename()) : title_;
    // / や C:\ のように名前の無いフォルダは、パスそのものを出す（空だと UI は「フォルダ無し」と見る）
    const std::string name = pathString(folder_.filename());
    return name.empty() ? pathString(folder_) : name;
}

struct Library::ScanBudget {
    size_t entries = kMaxEntries;   ///< 一覧に足せる残り
    size_t visits = kMaxVisits;     ///< 見てよい残り
    bool truncated = false;
    const std::atomic<bool>* cancel = nullptr;
    bool stop() const { return truncated || cancel->load(); }
};

/// フォルダの走査の仕方（フォルダを開いたときは既定のまま。インデックスの "dir" で変える）
struct Library::ScanOptions {
    int depth = 0;                       ///< 直下の深さ
    bool newestFirst = false;            ///< ファイルを更新日の新しい順に並べる（既定は名前順）
    std::vector<std::string> exclude;    ///< 出さないもの（* と ? の使える名前。/ を含めば走査の根からのパス）
    std::string keyPrefix;               ///< 開閉の鍵の前に付ける（同じフォルダを 2 か所に出したときに分ける）
};

namespace {

/// 走査で読んだフォルダ 1 つ（幅優先で読み、あとで深さ優先に並べる）
struct ScanNode {
    FileEntry entry;                 ///< このフォルダ（根は使わない）
    std::vector<size_t> dirs;        ///< 子のフォルダ（nodes の添字。名前順）
    std::vector<FileEntry> files;    ///< 直下の文書（並べる順）
    std::string rel;                 ///< 走査の根からのパス（/ 区切り。根は空）
};

/// * と ? だけの照合（大文字小文字は区別しない。? は UTF-8 の 1 文字）
bool globMatch(const std::string& pattern, const std::string& text) {
    size_t p = 0, t = 0, star = std::string::npos, mark = 0;
    auto next = [&](size_t i) {
        ++i;
        while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) ++i;
        return i;
    };
    while (t < text.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            mark = t;
        } else if (p < pattern.size() && pattern[p] == '?') {
            ++p;
            t = next(t);
        } else if (p < pattern.size() && pattern[p] == text[t]) {
            ++p;
            ++t;
        } else if (star != std::string::npos) {
            p = star + 1;
            t = mark = next(mark);
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

/// 除外の書き方に当たるか。/ を含まない書き方は名前だけ、含む書き方は走査の根からのパスと比べる
bool excluded(const std::vector<std::string>& patterns, const std::string& name, const std::string& rel) {
    for (const std::string& pat : patterns) {
        if (globMatch(lower(pat), lower(pat.find('/') == std::string::npos ? name : rel))) return true;
    }
    return false;
}

} // namespace

void Library::scanTree(const fs::path& root, const ScanOptions& opt, std::vector<FileEntry>& out, ScanBudget& b) {
    // 浅い階層から読む（深さ優先だと、名前順で前にある大きなフォルダが上限を使い切り、後ろのフォルダが出ない）
    std::vector<ScanNode> nodes(1);
    nodes[0].entry = FileEntry{std::string(), root, -1, true};   // 深さは根の直下を 0 として数え、出すときに opt.depth を足す
    std::deque<size_t> queue{0};
    auto byName = [](const FileEntry& x, const FileEntry& y) { return lower(x.name) < lower(y.name); };
    while (!queue.empty() && !b.stop()) {
        const size_t n = queue.front();
        queue.pop_front();
        const fs::path dir = nodes[n].entry.path;
        const int depth = nodes[n].entry.depth + 1;   // 中身の深さ
        const std::string relDir = nodes[n].rel.empty() ? std::string() : nodes[n].rel + "/";
        std::vector<FileEntry> dirs, files;
        std::error_code ec;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
             it.increment(ec)) {
            if (b.cancel->load()) return;
            if (b.visits == 0) {
                b.truncated = true;
                break;
            }
            --b.visits;
            const fs::path p = it->path();
            const std::string name = pathString(p.filename());
            if (excluded(opt.exclude, name, relDir + name)) continue;
            std::error_code e2;
            // シンボリックリンク・ジャンクションのフォルダはたどらない（輪になったり、フォルダの外へ出たりする）
            if (it->symlink_status(e2).type() == fs::file_type::directory) {
                if (depth + 1 < kMaxDepth && !skipDir(name)) dirs.push_back(FileEntry{name, p, depth, true, opt.keyPrefix + pathString(p)});
            } else if (isDocumentFile(p)) {
                files.push_back(FileEntry{name, p, depth, false});
            }
        }
        std::sort(dirs.begin(), dirs.end(), byName);
        std::sort(files.begin(), files.end(), byName);
        if (opt.newestFirst) {   // 同じ時刻なら名前順のまま
            std::map<fs::path, fs::file_time_type> times;
            for (const FileEntry& f : files) {
                std::error_code e2;
                const fs::file_time_type t = fs::last_write_time(f.path, e2);
                times[f.path] = e2 ? fs::file_time_type::min() : t;
            }
            std::stable_sort(files.begin(), files.end(),
                             [&](const FileEntry& x, const FileEntry& y) { return times[x.path] > times[y.path]; });
        }
        nodes[n].files = std::move(files);
        for (FileEntry& d : dirs) {
            nodes[n].dirs.push_back(nodes.size());
            queue.push_back(nodes.size());
            const std::string rel = relDir + d.name;
            nodes.push_back(ScanNode{std::move(d), {}, {}, rel});
        }
    }
    // 深さ優先に並べる（フォルダが先、ファイルが後）。Markdown を 1 つも含まないフォルダは出さない
    std::function<void(size_t, std::vector<FileEntry>&)> emit = [&](size_t n, std::vector<FileEntry>& dst) {
        for (size_t c : nodes[n].dirs) {
            std::vector<FileEntry> sub;
            emit(c, sub);
            if (sub.empty()) continue;
            if (b.entries == 0) {
                b.truncated = true;
                continue;
            }
            --b.entries;
            dst.push_back(nodes[c].entry);
            dst.back().depth += opt.depth;
            for (FileEntry& e : sub) dst.push_back(std::move(e));
        }
        for (const FileEntry& f : nodes[n].files) {
            if (b.entries == 0) {
                b.truncated = true;
                break;
            }
            --b.entries;
            dst.push_back(f);
            dst.back().depth += opt.depth;
        }
    };
    emit(0, out);
}

/**
 * インデックスの items を一覧にする。書式の違う項目・無いファイルは飛ばして warnings に残す。
 * 項目: "a.md" / {"file", "title"} / {"group", "open", "items"} / {"dir", "sort", "exclude"}（group と一緒にも書ける）
 */
struct Library::IndexReader {
    fs::path base;                        ///< インデックスのあるフォルダ
    std::vector<std::string>& warnings;
    ScanBudget& b;

    void warn(const std::string& at, const std::string& what) {
        if (warnings.size() < kMaxWarnings) warnings.push_back(at + ": " + what);
    }

    /// パスを直す。別のコンピューターを指すものは開かない（文書のリンクと同じ。インデックス自身がそこにあれば別）
    bool resolve(const std::string& at, const std::string& s, fs::path& out) {
        const fs::path rel = fs::u8path(s);
        out = (rel.is_absolute() ? rel : base / rel).lexically_normal().make_preferred();
        if (!out.has_filename()) out = out.parent_path();   // "docs/" の最後の区切り
        if (typeset::md::reachesNetwork(pathString(out)) && !typeset::md::reachesNetwork(pathString(base))) {
            warn(at, "ネットワークのパスは開きません: " + s);
            return false;
        }
        return true;
    }

    /// 文字列の値を読む。無ければ空、文字列でなければ警告して空
    std::string str(const json& j, const char* key, const std::string& at) {
        const auto it = j.find(key);
        if (it == j.end()) return {};
        if (it->is_string()) return it->get<std::string>();
        warn(at, std::string("\"") + key + "\" は文字列で書いてください");
        return {};
    }

    void file(const std::string& at, const std::string& s, const std::string& title, int depth, std::vector<FileEntry>& out) {
        fs::path p;
        if (!resolve(at, s, p)) return;
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) return warn(at, "ファイルがありません: " + s);
        if (!isDocumentFile(p)) return warn(at, "Markdown・テキスト・CSV ではありません: " + s);
        if (b.entries == 0) {
            b.truncated = true;
            return;
        }
        --b.entries;
        out.push_back(FileEntry{title.empty() ? pathString(p.filename()) : title, p, depth, false});
    }

    void dir(const json& j, const std::string& at, int depth, std::vector<FileEntry>& out) {
        const std::string s = str(j, "dir", at);
        fs::path p;
        if (s.empty() || !resolve(at, s, p)) return;
        std::error_code ec;
        if (!fs::is_directory(p, ec)) return warn(at, "フォルダがありません: " + s);
        ScanOptions opt;
        opt.depth = depth;
        opt.keyPrefix = at + "|";
        const std::string sort = str(j, "sort", at);
        if (sort == "mtime") opt.newestFirst = true;
        else if (!sort.empty() && sort != "name") warn(at, "\"sort\" は name か mtime です: " + sort);
        if (const auto it = j.find("exclude"); it != j.end()) {
            if (it->is_string()) opt.exclude.push_back(it->get<std::string>());
            else if (it->is_array() && std::all_of(it->begin(), it->end(), [](const json& e) { return e.is_string(); }))
                opt.exclude = it->get<std::vector<std::string>>();
            else warn(at, "\"exclude\" は文字列か文字列の配列で書いてください");
        }
        scanTree(p, opt, out, b);
    }

    void items(const json& list, const std::string& at, int depth, std::vector<FileEntry>& out) {
        if (!list.is_array()) return warn(at, "配列で書いてください");
        for (size_t i = 0; i < list.size() && !b.stop(); ++i) item(list[i], at + "[" + std::to_string(i) + "]", depth, out);
    }

    void item(const json& j, const std::string& at, int depth, std::vector<FileEntry>& out) {
        if (j.is_string()) return file(at, j.get<std::string>(), {}, depth, out);
        if (!j.is_object()) return warn(at, "文字列か { } で書いてください");
        if (j.contains("file")) {
            const std::string s = str(j, "file", at);
            if (!s.empty()) file(at, s, str(j, "title", at), depth, out);
            return;
        }
        if (!j.contains("group")) {
            if (j.contains("dir")) dir(j, at, depth, out);
            else warn(at, "\"file\"・\"group\"・\"dir\" のどれかが要ります");
            return;
        }
        const std::string name = str(j, "group", at);
        if (name.empty()) return warn(at, "\"group\" に名前がありません");
        if (depth >= kMaxGroupDepth) return warn(at, "グループの入れ子が深すぎます");
        if (!j.contains("items") && !j.contains("dir")) return warn(at, "グループに \"items\" か \"dir\" がありません");
        if (b.entries == 0) {
            b.truncated = true;
            return;
        }
        FileEntry g{name, {}, depth, true, at + "|" + name, true};
        if (const auto it = j.find("open"); it != j.end()) {
            if (it->is_boolean()) g.open = it->get<bool>();
            else warn(at, "\"open\" は true か false です");
        }
        std::vector<FileEntry> sub;
        --b.entries;
        if (j.contains("items")) items(j["items"], at + ".items", depth + 1, sub);
        if (j.contains("dir")) dir(j, at, depth + 1, sub);
        if (sub.empty()) {   // 中身の無いグループは、フォルダと同じく出さない
            ++b.entries;
            return;
        }
        out.push_back(std::move(g));
        out.insert(out.end(), std::make_move_iterator(sub.begin()), std::make_move_iterator(sub.end()));
    }
};

void Library::scanIndex(ScanResult& r, ScanBudget& b) {
    try {
        std::error_code ec;
        const std::uintmax_t size = fs::file_size(r.index, ec);
        if (ec) throw std::runtime_error("開けません");
        if (size > kMaxIndexBytes) throw std::runtime_error("大きすぎます");
        std::ifstream in(r.index, std::ios::binary);
        if (!in) throw std::runtime_error("開けません");
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const json j = json::parse(stripJsonComments(text));   // BOM は parse が読み飛ばす
        if (!j.is_object() || !j.contains("items")) throw std::runtime_error("\"items\" がありません");
        IndexReader reader{r.folder, r.warnings, b};
        r.title = reader.str(j, "title", "title");
        reader.items(j["items"], "items", 0, r.entries);
    } catch (const std::exception& ex) {
        r.failed = true;
        r.entries.clear();
        r.warnings.assign(1, ex.what());
    }
}

Library::~Library() { stopScan(); }

void Library::stopScan() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
    cancel_ = false;
    busy_ = false;
    std::lock_guard<std::mutex> lk(m_);
    ready_ = false;
}

void Library::startScan() {
    if (folder_.empty() || busy_) return;
    if (worker_.joinable()) worker_.join();   // 前の走査（終わっている）
    busy_ = true;
    ScanResult start;
    start.folder = folder_;
    start.index = index_;
    worker_ = std::thread([this, r = std::move(start)]() mutable {
        const auto t0 = std::chrono::steady_clock::now();
        ScanBudget b;
        b.cancel = &cancel_;
        if (r.index.empty()) scanTree(r.folder, ScanOptions{}, r.entries, b);
        else scanIndex(r, b);
        r.truncated = b.truncated;
        r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (cancel_) return;
        {
            std::lock_guard<std::mutex> lk(m_);
            ready_ = true;
            res_ = std::move(r);
        }
        busy_ = false;
        if (onScanDone) onScanDone();
    });
}

void Library::waitScan() {
    if (worker_.joinable()) worker_.join();
}

bool Library::applyScan() {
    ScanResult next;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (!ready_) return false;
        ready_ = false;
        next = std::move(res_);
    }
    if (next.folder != folder_ || next.index != index_) return false;   // 走査の間に別のものを開いた
    lastScanMs_ = next.ms;
    if (next.warnings != warnings_) {   // 走査し直すたびに同じ警告を出さない
        warnings_ = std::move(next.warnings);
        for (const std::string& w : warnings_) logError("mdyomu: " + pathString(index_) + ": " + w);
    }
    if (next.failed) return false;   // 書きかけで読めないときは、前の一覧のまま
    truncated_ = next.truncated;
    const bool changed = next.entries != entries_ || next.title != title_;
    title_ = std::move(next.title);
    if (changed) entries_ = std::move(next.entries);
    return changed;
}

bool Library::isOpen(const FileEntry& e) const {
    const auto it = openState_.find(e.key);
    return it == openState_.end() ? e.open : it->second;
}

std::vector<const FileEntry*> Library::visible() const {
    std::vector<const FileEntry*> out;
    int hideBelow = -1;   // 畳んだフォルダの深さ（その中を飛ばす）
    for (const FileEntry& e : entries_) {
        if (hideBelow >= 0) {
            if (e.depth > hideBelow) continue;
            hideBelow = -1;
        }
        out.push_back(&e);
        if (e.dir && !isOpen(e)) hideBelow = e.depth;
    }
    return out;
}

fs::path Library::activate(size_t visibleIndex) {
    const std::vector<const FileEntry*> v = visible();
    if (visibleIndex >= v.size()) return {};
    const FileEntry& e = *v[visibleIndex];
    if (!e.dir) return e.path;
    openState_[e.key] = !isOpen(e);
    return {};
}

json Library::filesJson(const fs::path& current) const {
    json a = json::array();
    for (const FileEntry* e : visible()) {
        json item{{"n", e->name}, {"d", e->depth}};
        if (e->dir) {
            item["dir"] = true;
            item["open"] = isOpen(*e);
        } else if (e->path == current) {
            item["cur"] = true;
        }
        a.push_back(std::move(item));
    }
    return a;
}

fs::path Library::firstDocument() const {
    if (!index_.empty()) {   // 書いた順で、開いているグループの中を先に。まだ読めていなければ空（読み終わってから開く）
        for (const FileEntry* e : visible()) {
            if (!e->dir) return e->path;
        }
        for (const FileEntry& e : entries_) {
            if (!e.dir) return e.path;
        }
        return {};
    }
    // 直下の README / index を優先し、無ければ最初のファイル。走査がまだなら直下だけを見る（走査を待たない）
    if (entries_.empty() && !folder_.empty()) {
        std::vector<fs::path> files;
        std::error_code ec;
        size_t n = 0;
        for (fs::directory_iterator it(folder_, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end && n < kMaxVisits; it.increment(ec), ++n) {
            std::error_code e2;
            if (it->is_regular_file(e2) && isDocumentFile(it->path())) files.push_back(it->path());
        }
        for (const char* want : {"readme.md", "index.md"}) {
            for (const fs::path& f : files) {
                if (lower(pathString(f.filename())) == want) return f;
            }
        }
        std::sort(files.begin(), files.end(),
                  [](const fs::path& a, const fs::path& b) { return lower(pathString(a.filename())) < lower(pathString(b.filename())); });
        const auto doc = std::find_if(files.begin(), files.end(), [](const fs::path& f) { return !isTableFile(f); });   // 表は後回し
        return doc != files.end() ? *doc : files.empty() ? fs::path() : files.front();
    }
    for (const char* want : {"readme.md", "index.md"}) {
        for (const FileEntry& e : entries_) {
            if (!e.dir && e.depth == 0 && lower(e.name) == want) return e.path;
        }
    }
    for (const FileEntry& e : entries_) {
        if (!e.dir && !isTableFile(e.path)) return e.path;   // 表は後回し
    }
    for (const FileEntry& e : entries_) {
        if (!e.dir) return e.path;
    }
    return {};
}

void Library::addRecent(const fs::path& file) {
    recents_.erase(std::remove(recents_.begin(), recents_.end(), file), recents_.end());
    recents_.insert(recents_.begin(), file);
    if (recents_.size() > kMaxRecents) recents_.resize(kMaxRecents);
}

json Library::recentJson() const {
    json a = json::array();
    for (const fs::path& r : recents_) a.push_back(json{{"n", pathString(r.filename())}, {"p", pathString(r.parent_path())}});
    return a;
}

} // namespace mdyomu
