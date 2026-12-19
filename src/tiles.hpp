// 本文の表示位置とタイル（横幅いっぱい × 512px の帯。ワーカースレッド 1 本で見えている所と上下を先に描く）。
// 縦組みの文書は 512px 幅 × 高さいっぱいの列のタイルで、右から左へ送る
// （jtypeset の tools/viewer/main.cpp から移したもの）
#pragma once

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "document.hpp"
#include "typeset/backend/raster.hpp"

namespace mdyomu {

constexpr int kTileH = 512;   // タイルの高さ（縦組みは幅。デバイス px）

inline int64_t floorDiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/**
 * 本文の表示（width / height は本文の領域のピクセル）。
 * scrollY は行送り方向（読む向き）の位置で、横組みは表示の上端、縦組み（Document::vertical）は表示の右端の、
 * 文書の始端からの距離（pt）。scrollX はそれと直交する向き（横組みは横、縦組みは縦）
 */
struct View {
    int width = 1280;       ///< ピクセル
    int height = 900;
    float density = 1.0f;   ///< 高 DPI の倍率（SDL_GetWindowPixelDensity）
    float zoom = 1.0f;      ///< 1 = 96dpi 相当（画として拡大。組み直さない）
    double scrollY = 0.0;   ///< 表示の始端の位置（文書の pt。横組みは上端、縦組みは右端）
    double scrollX = 0.0;   ///< 直交する向きの表示の始端（文書の pt。文書が窓より広い（縦組みは高い）ときだけ）
    bool reflow = false;    ///< 窓の幅（縦組みは高さ）で組み直す。false なら設定の幅で組んで画として拡大

    float scale() const { return zoom * density * 96.0f / 72.0f; }
    /// 行送り方向の表示の長さ（ピクセル。横組みは高さ、縦組みは幅）
    int along(const Document& d) const { return d.vertical ? width : height; }
    /// 直交する向きの表示の長さ（ピクセル）
    int across(const Document& d) const { return d.vertical ? height : width; }
    /// 行送り方向の表示の長さ（pt）
    double extent(const Document& d) const { return along(d) / scale(); }
    double maxScrollY(const Document& d) const { return std::max(0.0, d.contentHeight - extent(d)); }
    double maxScrollX(const Document& d) const {
        return std::max(0.0, static_cast<double>(d.vertical ? d.pageHeight : d.pageWidth) - across(d) / scale());
    }
    void clamp(const Document& d) {
        scrollY = std::clamp(scrollY, 0.0, maxScrollY(d));
        scrollX = std::clamp(scrollX, 0.0, maxScrollX(d));
    }
    /// 表示の始端の文書のデバイス座標（行送り方向。整数ピクセル単位でスクロールする）
    int64_t devTop() const { return std::llround(scrollY * scale()); }
    /// 縦組み: 表示の左端の文書のデバイス列（文書座標の x は右端が 0 で左へ負）
    int64_t devLeft() const { return -devTop() - width; }
    /// 直交する向きの文書の始端のピクセル位置（横組みは左端、縦組みは上端。窓より狭ければ中央に置く）
    float dx(const Document& d) const {
        const float s = scale();
        const float size = (d.vertical ? d.pageHeight : d.pageWidth) * s;
        const int room = across(d);
        return size < room ? std::floor((room - size) * 0.5f) : -std::round(static_cast<float>(scrollX) * s);
    }
    /// 文書座標 → 本文の領域のピクセル
    float screenX(const Document& d, double x) const {
        return d.vertical ? static_cast<float>(x * scale() - static_cast<double>(devLeft())) : static_cast<float>(dx(d) + x * scale());
    }
    float screenY(const Document& d, double y) const {
        return d.vertical ? static_cast<float>(dx(d) + y * scale()) : static_cast<float>(y * scale() - static_cast<double>(devTop()));
    }
    /// 本文の領域のピクセル → 文書座標
    typeset::Point toDoc(const Document& d, float px, float py) const {
        using typeset::Pt;
        const float s = scale();
        if (d.vertical) return typeset::Point{static_cast<Pt>((static_cast<double>(devLeft()) + px) / s), (py - dx(d)) / s};
        return typeset::Point{(px - dx(d)) / s, static_cast<Pt>((static_cast<double>(devTop()) + py) / s)};
    }
};

struct FrameStats {
    double ms = 0.0;
    size_t blocks = 0;
    size_t items = 0;
    int tilesWaited = 0;     ///< 描き上がるのを待ったタイル（見えているのにまだ無かった）
};

class TileCache {
public:
    TileCache() : worker_([this] { loop(); }) {}
    ~TileCache() {
        {
            std::lock_guard<std::mutex> lk(m_);
            quit_ = true;
        }
        cv_.notify_all();
        worker_.join();
    }

    /// 文書・大きさ・倍率・直交する向きの位置が変わったらタイルを捨てる（文書が変わったらグリフのキャッシュも）。
    /// vertical なら列のタイル（幅 kTileH × 高さ height）で、dx は縦のずらし
    void setParams(std::shared_ptr<const ViewDoc> doc, int width, int height, float scale, float dx, bool vertical) {
        std::lock_guard<std::mutex> lk(m_);
        if (doc != params_.doc) clearRenderer_ = true;
        if (doc == params_.doc && width == params_.width && scale == params_.scale && dx == params_.dx &&
            vertical == params_.vertical && (!vertical || height == params_.height)) {
            params_.height = height;
            return;
        }
        params_ = Params{params_.gen + 1, std::move(doc), width, height, scale, dx, vertical};
        tiles_.clear();
        queue_.clear();
    }

    /// 配色（0 = 明るい、1 = セピア、2 = 暗い）。変わったらタイルを捨てる
    void setTheme(int theme) {
        std::lock_guard<std::mutex> lk(m_);
        if (theme == theme_) return;
        theme_ = theme;
        ++params_.gen;
        tiles_.clear();
        queue_.clear();
    }
    int theme() const { return theme_; }

    /// 文書の外（と描く前のタイル）の色。ページ表示では机の灰色にする
    void setDesk(uint32_t argb) {
        std::lock_guard<std::mutex> lk(m_);
        if (argb == desk_) return;
        desk_ = argb;
        ++params_.gen;
        tiles_.clear();
        queue_.clear();
    }

    /// 配色の地の色（ARGB）
    static uint32_t themeBackground(int theme) { return applyTheme(0xFFFFFFFFu, theme); }

    /// 白地に描いた画素を配色に写す。セピアは紙とインクの色の間に、暗いは明度を反転して（色相はそのまま）落ち着いた色に
    static uint32_t applyTheme(uint32_t c, int theme) {
        if (theme == 0) return c;
        int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
        if (theme == 2) {
            const int sum = std::max({r, g, b}) + std::min({r, g, b});
            r += 255 - sum;
            g += 255 - sum;
            b += 255 - sum;
        }
        static const int lo[3][3] = {{0, 0, 0}, {0x2B, 0x22, 0x18}, {0x1E, 0x20, 0x24}};
        static const int hi[3][3] = {{255, 255, 255}, {0xF5, 0xEC, 0xD7}, {0xD8, 0xDA, 0xDE}};
        auto map = [&](int v, int ch) { return lo[theme][ch] + (hi[theme][ch] - lo[theme][ch]) * v / 255; };
        return (c & 0xFF000000u) | (static_cast<uint32_t>(map(r, 0)) << 16) | (static_cast<uint32_t>(map(g, 1)) << 8) |
               static_cast<uint32_t>(map(b, 2));
    }

    /// 描くのを止めてワーカーが手を離すまで待つ（組み直しの間はフォントを使わせない）。次の setParams で再開する
    void idle() {
        std::unique_lock<std::mutex> lk(m_);
        queue_.clear();
        tiles_.clear();
        params_.doc.reset();
        ++params_.gen;
        doneCv_.wait(lk, [&] { return !busy_; });
    }

    /// 画面（文書のデバイス座標 devTop から length 行。縦組みは devLeft から length 列）を buf（width × height）に
    /// 組み立てる。見えているタイルが無ければ描き上がるまで待つ。prefetch なら前後 2 枚ずつを先に描かせる
    FrameStats compose(int64_t devTop, int length, std::vector<uint32_t>& buf, bool prefetch = true) {
        const auto t0 = Clock::now();
        FrameStats st;
        std::unique_lock<std::mutex> lk(m_);
        const bool vertical = params_.vertical;
        const int width = vertical ? length : params_.width;
        const int height = vertical ? params_.height : length;
        buf.assign(static_cast<size_t>(width) * height, applyTheme(desk_, theme_));
        const int64_t n0 = floorDiv(devTop, kTileH), n1 = floorDiv(devTop + length - 1, kTileH);
        // 見えているタイルを先頭に（近い順）
        for (int64_t n = n1; n >= n0; --n) {
            if (request(n, true)) ++st.tilesWaited;
        }
        cv_.notify_all();
        doneCv_.wait(lk, [&] {
            for (int64_t n = n0; n <= n1; ++n) {
                auto it = tiles_.find(n);
                if (it != tiles_.end() && !it->second.ready) return false;
            }
            return true;
        });
        for (int64_t n = n0; n <= n1; ++n) {
            auto it = tiles_.find(n);
            if (it == tiles_.end()) continue;   // 文書の外
            const Tile& t = it->second;
            if (vertical) {
                // 列のタイル（幅 kTileH）の重なる列を行ごとに写す
                const int x0 = static_cast<int>(std::max<int64_t>(0, devTop - n * kTileH));
                const int x1 = static_cast<int>(std::min<int64_t>(kTileH, devTop + length - n * kTileH));
                const ptrdiff_t col = static_cast<ptrdiff_t>(n * kTileH + x0 - devTop);
                for (int y = 0; y < height && x1 > x0; ++y) {
                    std::copy_n(t.px.begin() + static_cast<ptrdiff_t>(y) * kTileH + x0, x1 - x0,
                                buf.begin() + static_cast<ptrdiff_t>(y) * width + col);
                }
            } else {
                for (int y = 0; y < kTileH; ++y) {
                    const int64_t row = n * kTileH + y - devTop;
                    if (row < 0 || row >= height) continue;
                    std::copy_n(t.px.begin() + static_cast<ptrdiff_t>(y) * width, width,
                                buf.begin() + static_cast<ptrdiff_t>(row) * width);
                }
            }
            st.blocks += t.stats.blocks;
            st.items += t.stats.items;
        }
        if (prefetch) {
            for (int64_t k = 1; k <= 2; ++k) {
                request(n1 + k, false);
                request(n0 - k, false);
            }
            cv_.notify_all();
        }
        // 遠いタイルを捨てる
        for (auto it = tiles_.begin(); it != tiles_.end();) {
            if (it->second.ready && (it->first < n0 - 4 || it->first > n1 + 4)) it = tiles_.erase(it);
            else ++it;
        }
        st.ms = msSince(t0);
        return st;
    }

private:
    struct Params {
        uint64_t gen = 0;
        std::shared_ptr<const ViewDoc> doc;
        int width = 0;
        int height = 0;          ///< 縦組みの列のタイルの高さ
        float scale = 1.0f;
        float dx = 0.0f;
        bool vertical = false;   ///< 列のタイル（文書のデバイス列で番号を振る。右端が 0 で左へ負）
    };
    struct Tile {
        bool ready = false;
        std::vector<uint32_t> px;
        typeset::view::RenderStats stats;
    };

    /// m_ を持って呼ぶ。まだ無いタイルを描く列に入れる（urgent なら先頭へ）。入れたら true
    bool request(int64_t n, bool urgent) {
        if (!params_.doc) return false;
        const double len = params_.doc->doc.height * params_.scale;
        if (params_.vertical ? (n >= 0 || static_cast<double>(n + 1) * kTileH < -len)
                             : (n < 0 || static_cast<double>(n) * kTileH > len)) {
            return false;
        }
        auto it = tiles_.find(n);
        if (it != tiles_.end()) {
            if (urgent && !it->second.ready) {
                // 先描きの列にあるものを先頭へ
                auto q = std::find(queue_.begin(), queue_.end(), n);
                if (q != queue_.end()) {
                    queue_.erase(q);
                    queue_.push_front(n);
                    return true;
                }
            }
            return false;
        }
        tiles_[n] = Tile{};
        if (urgent) queue_.push_front(n);
        else queue_.push_back(n);
        return urgent;
    }

    void loop() {
        typeset::backend::RasterRenderer renderer;
        std::unique_lock<std::mutex> lk(m_);
        while (true) {
            cv_.wait(lk, [&] { return quit_ || !queue_.empty(); });
            if (quit_) return;
            const int64_t n = queue_.front();
            queue_.pop_front();
            const Params p = params_;
            const int theme = theme_;
            const uint32_t desk = desk_;
            if (!p.doc) continue;
            if (clearRenderer_) {
                renderer.clearCache();
                clearRenderer_ = false;
            }
            busy_ = true;
            lk.unlock();
            Tile t;
            if (p.vertical) {
                t.px.assign(static_cast<size_t>(kTileH) * p.height, desk);
                typeset::view::renderColumns(renderer, p.doc->index, p.scale, p.dx, n * kTileH, t.px.data(), kTileH, p.height,
                                             kTileH, &t.stats);
            } else {
                t.px.assign(static_cast<size_t>(p.width) * kTileH, desk);
                typeset::view::renderRows(renderer, p.doc->index, p.scale, p.dx, n * kTileH, t.px.data(), p.width, kTileH,
                                          p.width, &t.stats);
            }
            if (theme != 0) {
                for (uint32_t& px : t.px) px = applyTheme(px, theme);
            }
            t.ready = true;
            lk.lock();
            busy_ = false;
            if (p.gen == params_.gen) {
                auto it = tiles_.find(n);
                if (it != tiles_.end()) it->second = std::move(t);
            }
            doneCv_.notify_all();
        }
    }

    std::mutex m_;
    std::condition_variable cv_;       ///< ワーカーを起こす
    std::condition_variable doneCv_;   ///< タイルが描き上がった
    Params params_;
    int theme_ = 0;
    uint32_t desk_ = 0xFFFFFFFFu;
    std::map<int64_t, Tile> tiles_;    ///< ready でないものは描く列にある
    std::deque<int64_t> queue_;
    bool quit_ = false;
    bool busy_ = false;                ///< ワーカーが描いている（m_ を離している）
    bool clearRenderer_ = false;
    std::thread worker_;
};

} // namespace mdyomu
