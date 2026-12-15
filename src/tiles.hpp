// 本文の表示位置とタイル（横幅いっぱい × 512px の帯。ワーカースレッド 1 本で見えている所と上下を先に描く）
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

constexpr int kTileH = 512;   // タイルの高さ（デバイス px）

inline int64_t floorDiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/// 本文の表示（width / height は本文の領域のピクセル）
struct View {
    int width = 1280;       ///< ピクセル
    int height = 900;
    float density = 1.0f;   ///< 高 DPI の倍率（SDL_GetWindowPixelDensity）
    float zoom = 1.0f;      ///< 1 = 96dpi 相当（画として拡大。組み直さない）
    double scrollY = 0.0;   ///< 表示の上端（文書の pt）
    double scrollX = 0.0;   ///< 表示の左端（文書の pt。文書が窓より広いときだけ）
    bool reflow = false;    ///< 窓の幅で組み直す（拡大は文字を大きくして組み直す）。false なら設定の幅で組んで画として拡大

    float scale() const { return zoom * density * 96.0f / 72.0f; }
    double maxScrollY(const Document& d) const { return std::max(0.0, d.contentHeight - height / scale()); }
    double maxScrollX(const Document& d) const {
        return std::max(0.0, static_cast<double>(d.pageWidth) - width / scale());
    }
    void clamp(const Document& d) {
        scrollY = std::clamp(scrollY, 0.0, maxScrollY(d));
        scrollX = std::clamp(scrollX, 0.0, maxScrollX(d));
    }
    /// 画面の上端の文書のデバイス行（整数ピクセル単位でスクロールする）
    int64_t devTop() const { return std::llround(scrollY * scale()); }
    /// 文書の左端のピクセル位置（窓より狭ければ中央に置く）
    float dx(const Document& d) const {
        const float s = scale();
        const float pageW = d.pageWidth * s;
        return pageW < width ? std::floor((width - pageW) * 0.5f) : -std::round(static_cast<float>(scrollX) * s);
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

    /// 文書・幅・倍率・横位置が変わったらタイルを捨てる（文書が変わったらグリフのキャッシュも）
    void setParams(std::shared_ptr<const ViewDoc> doc, int width, float scale, float dx) {
        std::lock_guard<std::mutex> lk(m_);
        if (doc != params_.doc) clearRenderer_ = true;
        if (doc == params_.doc && width == params_.width && scale == params_.scale && dx == params_.dx) return;
        params_ = Params{params_.gen + 1, std::move(doc), width, scale, dx};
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

    /// 画面（文書のデバイス行 devTop から height 行）を buf に組み立てる。見えているタイルが無ければ描き上がるまで待つ。
    /// prefetch なら上下 2 枚ずつを先に描かせる
    FrameStats compose(int64_t devTop, int height, std::vector<uint32_t>& buf, bool prefetch = true) {
        const auto t0 = Clock::now();
        FrameStats st;
        std::unique_lock<std::mutex> lk(m_);
        const int width = params_.width;
        buf.assign(static_cast<size_t>(width) * height, applyTheme(desk_, theme_));
        const int64_t n0 = floorDiv(devTop, kTileH), n1 = floorDiv(devTop + height - 1, kTileH);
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
            for (int y = 0; y < kTileH; ++y) {
                const int64_t row = n * kTileH + y - devTop;
                if (row < 0 || row >= height) continue;
                std::copy_n(t.px.begin() + static_cast<ptrdiff_t>(y) * width, width,
                            buf.begin() + static_cast<ptrdiff_t>(row) * width);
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
        float scale = 1.0f;
        float dx = 0.0f;
    };
    struct Tile {
        bool ready = false;
        std::vector<uint32_t> px;
        typeset::view::RenderStats stats;
    };

    /// m_ を持って呼ぶ。まだ無いタイルを描く列に入れる（urgent なら先頭へ）。入れたら true
    bool request(int64_t n, bool urgent) {
        if (!params_.doc || n < 0 || static_cast<double>(n) * kTileH > params_.doc->doc.height * params_.scale) {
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
            t.px.assign(static_cast<size_t>(p.width) * kTileH, desk);
            typeset::view::renderRows(renderer, p.doc->index, p.scale, p.dx, n * kTileH, t.px.data(), p.width, kTileH, p.width,
                             &t.stats);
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
