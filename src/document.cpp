#include "document.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include "typeset/view/document_text.hpp"

namespace mdyomu {

using namespace typeset;

double msSince(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

std::string pathString(const std::filesystem::path& p) {
#if defined(__cpp_char8_t)
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
#else
    return p.u8string();
#endif
}

void logError(const std::string& s) { std::fprintf(stderr, "%s\n", s.c_str()); }

std::string Document::fileName() const { return pathString(std::filesystem::u8path(path).filename()); }

/// 設定の判型の幅を置き換える
page::PageMaster masterFor(const page::PageMaster& base, const LoadOptions& lo) {
    page::PageMaster master = base;
    if (lo.widthPt > 0.0f) master.size.w = lo.widthPt + master.margin.inner + master.margin.outer;
    if (lo.pageWidthPt > 0.0f) {
        // 余白が幅の 1/4 を越えないように縮める（狭い窓）
        const float side = master.margin.inner + master.margin.outer;
        const float maxSide = lo.pageWidthPt * 0.25f;
        if (side > maxSide && side > 0.0f) {
            master.margin.inner *= maxSide / side;
            master.margin.outer *= maxSide / side;
        }
        master.size.w = lo.pageWidthPt;
    }
    return master;
}

namespace {

/// 組んだ結果を文書に入れて索引を作る
void setLayout(Document& d, page::ContinuousDocument doc, float lineLength, bool interim) {
    auto vd = std::make_shared<ViewDoc>();
    vd->doc = std::move(doc);
    const auto t0 = Clock::now();
    vd->index = view::DocumentIndex(vd->doc);
    d.indexMs = msSince(t0);
    d.pageWidth = vd->doc.pageSize.w;
    d.contentHeight = vd->doc.height;
    d.lineLength = lineLength;
    d.interim = interim;
    d.items = 0;
    for (const page::BlockResult& b : vd->doc.blocks) {
        d.items += b.dl.items.size();
    }
    d.blocks = vd->doc.blocks.size();
    d.view = std::move(vd);
}

} // namespace

/// 全文を組み直す（幅を変えたとき。シェイピングはキャッシュから）
void relayoutFull(Document& d, const LoadOptions& lo) {
    const page::PageMaster master = masterFor(d.baseMaster, lo);
    page::ContinuousOptions co;
    co.notes = lo.notes;
    const auto t0 = Clock::now();
    page::ContinuousDocument doc = d.conv->layoutContinuous(master, co);
    d.layoutMs = msSince(t0);
    setLayout(d, std::move(doc), master.size.w - master.margin.inner - master.margin.outer, false);
}

/**
 * 見えている所だけ組み直す（ビューワー化検討.md §7.4）。文書座標 [y0, y1) に掛かる Flow のブロックを前の結果の再開点から
 * 新しい幅で組み、ほかのブロックは高さを推定した空箱にする（段落のあるブロックは 高さ × 旧版面幅 / 新版面幅）。
 * 全文を組み直すまでのつなぎ。組んだ時間（ms）を返す
 */
double relayoutVisible(Document& d, const LoadOptions& lo, double y0, double y1) {
    const page::ContinuousDocument& old = d.view->doc;
    const page::PageMaster master = masterFor(d.baseMaster, lo);
    const float newLine = master.size.w - master.margin.inner - master.margin.outer;
    size_t first = static_cast<size_t>(-1), last = 0;
    for (size_t i = view::blockAt(old, y0); i < old.blocks.size() && old.blocks[i].top < y1; ++i) {
        const page::BlockResult& b = old.blocks[i];
        if (b.kind != page::BlockResult::Kind::Block) continue;
        first = std::min(first, b.blockIndex);
        last = std::max(last, b.blockIndex);
    }
    const auto t0 = Clock::now();
    page::ContinuousDocument part;
    if (first != static_cast<size_t>(-1)) {
        page::ContinuousOptions co;
        co.notes = lo.notes;
        co.firstBlock = first;
        co.endBlock = last + 1;
        co.resumeFrom = &old;
        part = d.conv->layoutContinuous(master, co);
    }
    const double ms = msSince(t0);

    // 前の文書のブロックの並びのまま、組んだものを差し替え、ほかは推定の高さの空箱にする
    page::ContinuousDocument doc;
    doc.writingMode = old.writingMode;
    doc.headings = part.blocks.empty() ? old.headings : part.headings;
    const double ratio = newLine > 0.0f && d.lineLength > 0.0f ? d.lineLength / newLine : 1.0;
    double pos = old.blocks.empty() ? 0.0 : old.blocks.front().top;
    size_t k = 0;
    for (const page::BlockResult& b : old.blocks) {
        page::BlockResult nb;
        if (b.kind == page::BlockResult::Kind::Block && b.blockIndex >= first && b.blockIndex <= last &&
            k < part.blocks.size()) {
            nb = std::move(part.blocks[k++]);
        } else {
            nb.kind = b.kind;
            nb.blockIndex = b.blockIndex;
            nb.resume = b.resume;
            const bool text = !b.paragraphs.empty() || b.dl.items.empty();
            nb.height = static_cast<Pt>(text ? b.height * ratio : b.height);
            for (page::Anchor a : b.anchors) {
                a.pos = static_cast<Pt>(text ? a.pos * ratio : a.pos);
                nb.anchors.push_back(a);
            }
        }
        nb.top = pos;
        nb.dl.page = Size{master.size.w, nb.height};
        pos += nb.height;
        doc.blocks.push_back(std::move(nb));
    }
    doc.height = pos + master.margin.bottom;
    doc.pageSize = Size{master.size.w, static_cast<Pt>(doc.height)};
    setLayout(d, std::move(doc), newLine, true);
    return ms;
}

Document loadDocument(const std::string& path, const LoadOptions& lo) {
    Document d;
    d.path = pathString(std::filesystem::absolute(std::filesystem::u8path(path)));
    std::string md;
    if (!md::readFileBytes(path, md)) throw std::runtime_error("cannot read " + path);
    const auto abs = std::filesystem::u8path(d.path);

    auto t0 = Clock::now();
    d.conv = std::make_shared<md::Converter>(md::Options{}, pathString(abs.parent_path()), lo.overrides);
    d.conv->convert(md);
    d.convertMs = msSince(t0);
    for (const std::string& w : d.conv->warnings()) logError("mdyomu: warning: " + w);

    d.baseMaster = d.conv->pageSequence().master;
    if (d.baseMaster.writingMode != WritingMode::HorizontalTb) logError("mdyomu: 縦組みはまだ扱わないので横組みで組みます");
    if (d.baseMaster.columns != 1) logError("mdyomu: 段組はまだ扱わないので 1 段で組みます");
    relayoutFull(d, lo);

    return d;
}


} // namespace mdyomu
