#include "library.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>

#include "document.hpp"

namespace mdyomu {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr int kMaxDepth = 8;           // これより深いフォルダは見ない
constexpr size_t kMaxEntries = 5000;   // 項目の上限（大きなフォルダを開いても固まらないように）
constexpr size_t kMaxRecents = 20;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool skipDir(const std::string& name) {
    return name.empty() || name[0] == '.' || name == "node_modules" || name == "build" || name == "__pycache__";
}

} // namespace

bool isMarkdownFile(const fs::path& p) {
    const std::string ext = lower(pathString(p.extension()));
    return ext == ".md" || ext == ".markdown" || ext == ".mdown" || ext == ".mkd";
}

json Settings::toJson() const {
    return json{{"lang", lang}, {"theme", theme}, {"font", font}, {"view", view}, {"writing", writing}, {"paper", paper}, {"spread", spread}, {"spreadCover", spreadCover},
                {"size", size},
                {"lineHeight", lineHeight}, {"zoom", zoom}, {"sidebar", sidebar}};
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
    pick("paper", paper, {"auto", "A4", "A5", "B6", "文庫"});
    size = std::clamp(j.value("size", size), 0.0, 40.0);
    lineHeight = std::clamp(j.value("lineHeight", lineHeight), 0.0, 4.0);
    zoom = std::clamp(j.value("zoom", zoom), 0.25f, 8.0f);
    sidebar = j.value("sidebar", sidebar);
    spread = j.value("spread", spread);
    spreadCover = j.value("spreadCover", spreadCover);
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
    if (abs != folder_) collapsed_.clear();
    folder_ = abs;
    entries_.clear();
    rescan();
    return true;
}

void Library::scanDir(const fs::path& dir, int depth, std::vector<FileEntry>& out, size_t& budget) const {
    std::vector<FileEntry> dirs, files;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        const fs::path p = it->path();
        const std::string name = pathString(p.filename());
        std::error_code e2;
        // シンボリックリンク・ジャンクションのフォルダはたどらない（輪になったり、フォルダの外へ出たりする）
        if (it->symlink_status(e2).type() == fs::file_type::directory) {
            if (depth + 1 < kMaxDepth && !skipDir(name)) dirs.push_back(FileEntry{name, p, depth, true});
        } else if (isMarkdownFile(p)) {
            files.push_back(FileEntry{name, p, depth, false});
        }
    }
    auto byName = [](const FileEntry& a, const FileEntry& b) { return lower(a.name) < lower(b.name); };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    // フォルダを先に。Markdown を 1 つも含まないフォルダは出さない
    for (FileEntry& d : dirs) {
        if (budget == 0) return;
        std::vector<FileEntry> sub;
        scanDir(d.path, depth + 1, sub, budget);
        if (sub.empty()) continue;
        out.push_back(std::move(d));
        --budget;
        for (FileEntry& s : sub) out.push_back(std::move(s));
    }
    for (FileEntry& f : files) {
        if (budget == 0) return;
        out.push_back(std::move(f));
        --budget;
    }
}

bool Library::rescan() {
    if (folder_.empty()) return false;
    std::vector<FileEntry> next;
    size_t budget = kMaxEntries;
    scanDir(folder_, 0, next, budget);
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
    // 直下の README / index を優先し、無ければ最初のファイル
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
