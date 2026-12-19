#include "library.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <deque>
#include <functional>
#include <fstream>

#include "document.hpp"

namespace mdyomu {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr int kMaxDepth = 8;           // これより深いフォルダは見ない
constexpr size_t kMaxEntries = 5000;   // 一覧の項目の上限
constexpr size_t kMaxVisits = 20000;   // 見るフォルダの中身の上限（Markdown の少ない大きなフォルダを全部歩かないように）
constexpr size_t kMaxRecents = 20;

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

} // namespace

bool isMarkdownFile(const fs::path& p) {
    const std::string ext = lower(pathString(p.extension()));
    return ext == ".md" || ext == ".markdown" || ext == ".mdown" || ext == ".mkd";
}

bool isTextFile(const fs::path& p) { return lower(pathString(p.extension())) == ".txt"; }

bool isDocumentFile(const fs::path& p) { return isMarkdownFile(p) || isTextFile(p); }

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
    auto pick = [&](const char* key, std::string& v, std::initializer_list<const char*> allowed) {
        const std::string s = j.value(key, v);
        for (const char* a : allowed) {
            if (s == a) v = s;
        }
    };
    pick("lang", lang, {"auto", "ja", "en"});
    pick("theme", theme, {"light", "sepia", "dark"});
    pick("font", font, {"auto", "serif", "sans"});
    pick("view", view, {"scroll", "page"});
    pick("writing", writing, {"auto", "horizontal", "vertical"});
    // 本文の設定を分ける前の設定ファイルは、連続表示の本文の設定をページ表示にも使う
    if (!j.contains("pageWriting")) pageWriting = j.value("writing", pageWriting);
    if (!j.contains("pageFont")) pageFont = j.value("font", pageFont);
    if (!j.contains("pageSize") && j.contains("size") && j["size"].is_number()) pageSize = j["size"].get<double>();
    if (!j.contains("pageLineHeight") && j.contains("lineHeight") && j["lineHeight"].is_number()) pageLineHeight = j["lineHeight"].get<double>();
    pick("pageWriting", pageWriting, {"auto", "horizontal", "vertical"});
    pick("pageFont", pageFont, {"auto", "serif", "sans"});
    if (j.contains("pageSize") && j["pageSize"].is_number()) pageSize = j["pageSize"].get<double>();
    if (j.contains("pageLineHeight") && j["pageLineHeight"].is_number()) pageLineHeight = j["pageLineHeight"].get<double>();
    pageSize = std::clamp(pageSize, 0.0, 40.0);
    pageLineHeight = std::clamp(pageLineHeight, 0.0, 4.0);
    pick("paper", paper, {"auto", "A4", "A5", "B5", "B6", "文庫", "新書"});
    pick("header", header, {"auto", "on", "off"});
    pick("folio", folio, {"auto", "on", "off"});
    pick("textFormat", textFormat, {"text", "plain"});
    pick("textWriting", textWriting, {"vertical", "horizontal"});
    size = std::clamp(j.value("size", size), 0.0, 40.0);
    lineHeight = std::clamp(j.value("lineHeight", lineHeight), 0.0, 4.0);
    zoom = std::clamp(j.value("zoom", zoom), 0.25f, 8.0f);
    sidebar = j.value("sidebar", sidebar);
    spread = j.value("spread", spread);
    spreadCover = j.value("spreadCover", spreadCover);
    // 型の違う値は読まない（壊れた設定ファイルで落ちない）
    auto num = [&](const char* key, int& v, int lo, int hi) {
        if (j.contains(key) && j[key].is_number()) v = std::clamp(j[key].get<int>(), lo, hi);
    };
    auto flag = [&](const char* key, bool& v) {
        if (j.contains(key) && j[key].is_boolean()) v = j[key].get<bool>();
    };
    num("margin", margin, 0, 50);
    num("columns", columns, 0, 3);
    num("tcyDigits", tcyDigits, 0, 4);
    num("uprightCapitals", uprightCapitals, 0, 6);
    flag("autoEnglish", autoEnglish);
    flag("verticalQuotes", verticalQuotes);
    flag("dpiScale", dpiScale);
}

void Library::load(const fs::path& prefDir) {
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
        if (j.contains("settings")) settings.fromJson(j["settings"]);
        loaded = true;
        const std::string folder = j.value("folder", "");
        std::error_code ec;
        if (!folder.empty() && fs::is_directory(fs::u8path(folder), ec)) setFolder(fs::u8path(folder));
    } catch (const std::exception& ex) {
        logError(std::string("mdyomu: ") + pathString(prefFile_) + ": " + ex.what());
    }
}

void Library::save() const {
    if (prefFile_.empty()) return;
    json j;
    j["recent"] = json::array();
    for (const fs::path& r : recents_) j["recent"].push_back(pathString(r));
    j["folder"] = folder_.empty() ? std::string() : pathString(folder_);
    j["tab"] = tab;
    j["settings"] = settings.toJson();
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
    stopScan();
    if (abs != folder_) collapsed_.clear();
    folder_ = abs;
    entries_.clear();
    truncated_ = false;
    lastScanMs_ = 0.0;
    startScan();
    return true;
}

struct Library::ScanBudget {
    size_t entries = kMaxEntries;   ///< 一覧に足せる残り
    size_t visits = kMaxVisits;     ///< 見てよい残り
    bool truncated = false;
    const std::atomic<bool>* cancel = nullptr;
    bool stop() const { return truncated || cancel->load(); }
};

namespace {

/// 走査で読んだフォルダ 1 つ（幅優先で読み、あとで深さ優先に並べる）
struct ScanNode {
    FileEntry entry;                 ///< このフォルダ（根は使わない）
    std::vector<size_t> dirs;        ///< 子のフォルダ（nodes の添字。名前順）
    std::vector<FileEntry> files;    ///< 直下の Markdown（名前順）
};

} // namespace

void Library::scanTree(const fs::path& root, std::vector<FileEntry>& out, ScanBudget& b) {
    // 浅い階層から読む（深さ優先だと、名前順で前にある大きなフォルダが上限を使い切り、後ろのフォルダが出ない）
    std::vector<ScanNode> nodes(1);
    nodes[0].entry = FileEntry{std::string(), root, -1, true};
    std::deque<size_t> queue{0};
    auto byName = [](const FileEntry& x, const FileEntry& y) { return lower(x.name) < lower(y.name); };
    while (!queue.empty() && !b.stop()) {
        const size_t n = queue.front();
        queue.pop_front();
        const fs::path dir = nodes[n].entry.path;
        const int depth = nodes[n].entry.depth + 1;   // 中身の深さ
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
            std::error_code e2;
            // シンボリックリンク・ジャンクションのフォルダはたどらない（輪になったり、フォルダの外へ出たりする）
            if (it->symlink_status(e2).type() == fs::file_type::directory) {
                if (depth + 1 < kMaxDepth && !skipDir(name)) dirs.push_back(FileEntry{name, p, depth, true});
            } else if (isDocumentFile(p)) {
                files.push_back(FileEntry{name, p, depth, false});
            }
        }
        std::sort(dirs.begin(), dirs.end(), byName);
        std::sort(files.begin(), files.end(), byName);
        nodes[n].files = std::move(files);
        for (FileEntry& d : dirs) {
            nodes[n].dirs.push_back(nodes.size());
            queue.push_back(nodes.size());
            nodes.push_back(ScanNode{std::move(d), {}, {}});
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
            for (FileEntry& e : sub) dst.push_back(std::move(e));
        }
        for (const FileEntry& f : nodes[n].files) {
            if (b.entries == 0) {
                b.truncated = true;
                break;
            }
            --b.entries;
            dst.push_back(f);
        }
    };
    emit(0, out);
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
    const fs::path dir = folder_;
    worker_ = std::thread([this, dir] {
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<FileEntry> next;
        ScanBudget b;
        b.cancel = &cancel_;
        scanTree(dir, next, b);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (cancel_) return;
        {
            std::lock_guard<std::mutex> lk(m_);
            ready_ = true;
            resFolder_ = dir;
            res_ = std::move(next);
            resTruncated_ = b.truncated;
            resMs_ = ms;
        }
        busy_ = false;
        if (onScanDone) onScanDone();
    });
}

void Library::waitScan() {
    if (worker_.joinable()) worker_.join();
}

bool Library::applyScan() {
    std::vector<FileEntry> next;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (!ready_) return false;
        ready_ = false;
        if (resFolder_ != folder_) return false;   // 走査の間に別のフォルダを開いた
        next = std::move(res_);
        truncated_ = resTruncated_;
        lastScanMs_ = resMs_;
    }
    const bool changed = next.size() != entries_.size() ||
                         !std::equal(next.begin(), next.end(), entries_.begin(), [](const FileEntry& a, const FileEntry& b) {
                             return a.path == b.path && a.dir == b.dir;
                         });
    if (changed) entries_ = std::move(next);
    return changed;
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
        if (e.dir && collapsed_.count(e.path)) hideBelow = e.depth;
    }
    return out;
}

fs::path Library::activate(size_t visibleIndex) {
    const std::vector<const FileEntry*> v = visible();
    if (visibleIndex >= v.size()) return {};
    const FileEntry& e = *v[visibleIndex];
    if (!e.dir) return e.path;
    if (!collapsed_.erase(e.path)) collapsed_.insert(e.path);
    return {};
}

json Library::filesJson(const fs::path& current) const {
    json a = json::array();
    for (const FileEntry* e : visible()) {
        json item{{"n", e->name}, {"d", e->depth}};
        if (e->dir) {
            item["dir"] = true;
            item["open"] = collapsed_.count(e->path) == 0;
        } else if (e->path == current) {
            item["cur"] = true;
        }
        a.push_back(std::move(item));
    }
    return a;
}

fs::path Library::firstDocument() const {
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
        return files.empty() ? fs::path() : files.front();
    }
    for (const char* want : {"readme.md", "index.md"}) {
        for (const FileEntry& e : entries_) {
            if (!e.dir && e.depth == 0 && lower(e.name) == want) return e.path;
        }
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
