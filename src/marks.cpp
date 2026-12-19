#include "marks.hpp"

#include <algorithm>
#include <cmath>

namespace mdyomu {

using namespace typeset;

namespace {

/// 文書座標の矩形を画面に掛け合わせる（乗算。タイルは汚さない）
void tint(std::vector<uint32_t>& buf, const View& v, const Document& d, const Rect& r, uint32_t rgb) {
    const int x0 = std::max(0, static_cast<int>(std::floor(v.screenX(d, r.x))));
    const int x1 = std::min(v.width, static_cast<int>(std::ceil(v.screenX(d, r.right()))));
    const int y0 = std::max(0, static_cast<int>(std::floor(v.screenY(d, r.y))));
    const int y1 = std::min(v.height, static_cast<int>(std::ceil(v.screenY(d, r.bottom()))));
    const uint32_t cr = (rgb >> 16) & 0xFF, cg = (rgb >> 8) & 0xFF, cb = rgb & 0xFF;
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = buf.data() + static_cast<size_t>(y) * v.width;
        for (int x = x0; x < x1; ++x) {
            const uint32_t p = row[x];
            const uint32_t r8 = ((p >> 16) & 0xFF) * cr / 255, g8 = ((p >> 8) & 0xFF) * cg / 255, b8 = (p & 0xFF) * cb / 255;
            row[x] = 0xFF000000u | (r8 << 16) | (g8 << 8) | b8;
        }
    }
}

} // namespace

void drawMarks(std::vector<uint32_t>& buf, const View& v, const Document& d, const Marks& m) {
    const page::ContinuousDocument& doc = d.view->doc;
    const double y0 = v.scrollY, y1 = v.scrollY + v.extent(d);   // 行送り方向の位置
    std::vector<Rect> rects;
    if (!m.hits.empty()) {
        // 見えているブロックの当たりだけ（当たりは文書の順に並ぶ）
        const size_t b0 = view::blockAt(doc, y0), b1 = view::blockAt(doc, y1);
        auto it = std::lower_bound(m.hits.begin(), m.hits.end(), b0,
                                   [](const view::TextRange& h, size_t b) { return h.start.block < b; });
        for (; it != m.hits.end() && it->start.block <= b1; ++it) {
            const bool cur = static_cast<size_t>(it - m.hits.begin()) == m.current;
            view::selectionRects(doc, it->start, it->end, y0, y1, rects);
            for (const Rect& r : rects) tint(buf, v, d, r, cur ? 0xFF9632u : 0xFFE45Cu);
        }
    }
    if (m.hasSelection()) {
        view::selectionRects(doc, *m.selA, *m.selB, y0, y1, rects);
        for (const Rect& r : rects) tint(buf, v, d, r, 0xA8C8FFu);
    }
}

/// 検索の当たり current が見えるようにスクロールする（見えていれば動かさない）
void revealHit(View& v, const Document& d, const Marks& m) {
    if (m.hits.empty()) return;
    std::vector<Rect> rects;
    view::selectionRects(d.view->doc, m.hits[m.current].start, m.hits[m.current].end, 0.0, d.contentHeight, rects);
    if (rects.empty()) return;
    // 行送り方向の位置（縦組みは右端からの距離 = −x）
    const double top = d.vertical ? -rects.front().right() : rects.front().y;
    const double bottom = d.vertical ? -rects.back().x : rects.back().bottom();
    const double h = v.extent(d);
    if (top < v.scrollY || bottom > v.scrollY + h) v.scrollY = top - h * 0.3;
    v.clamp(d);
}

} // namespace mdyomu
