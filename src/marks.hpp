// 選択範囲と検索の当たりの強調（タイルは汚さず、組み立てた画面に掛け合わせる）
// （jtypeset の tools/viewer/main.cpp から移したもの）
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "tiles.hpp"
#include "typeset/view/document_text.hpp"

namespace mdyomu {

/// 選択範囲と検索の当たり
struct Marks {
    std::optional<typeset::view::TextPos> selA, selB;
    std::u16string query;
    std::vector<typeset::view::TextRange> hits;
    size_t current = 0;

    bool hasSelection() const { return selA && selB && *selA != *selB; }
    void clear() {
        selA.reset();
        selB.reset();
        hits.clear();
        current = 0;
    }
};

void drawMarks(std::vector<uint32_t>& buf, const View& v, const Document& d, const Marks& m);
/// 検索の当たり current が見えるようにスクロールする（見えていれば動かさない）
void revealHit(View& v, const Document& d, const Marks& m);

} // namespace mdyomu
