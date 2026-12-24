#include "document.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include "typeset/backend/pdf_writer.hpp"
#include "typeset/text/encoding.hpp"
#include "typeset/text/utf.hpp"
#include "typeset/view/document_text.hpp"
#include "library.hpp"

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

/// 縦組み（右から左）で組む判型か（連続表示も縦組みで組む）
static bool verticalMaster(const page::PageMaster& m) { return m.writingMode == WritingMode::VerticalRl; }

/// 設定の判型の幅を置き換える（縦組みなら高さ。行の長さの向き）
page::PageMaster masterFor(const page::PageMaster& base, const LoadOptions& lo) {
    page::PageMaster master = base;
    if (verticalMaster(base)) {
        if (lo.widthPt > 0.0f) master.size.h = lo.widthPt + master.margin.top + master.margin.bottom;
        if (lo.pageHeightPt > 0.0f) {
            // 余白が高さの 1/4 を越えないように縮める（低い窓）
            const float side = master.margin.top + master.margin.bottom;
            const float maxSide = lo.pageHeightPt * 0.25f;
            if (side > maxSide && side > 0.0f) {
                master.margin.top *= maxSide / side;
                master.margin.bottom *= maxSide / side;
            }
            master.size.h = lo.pageHeightPt;
        }
        return master;
    }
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

/**
 * ページに組む。headerFileName なら、題名の無い文書の柱（"{title}"）をファイル名にする（kakupad と同じ）
 */
std::vector<page::Page> layoutPages(md::Converter& conv, const std::string& path, bool headerFileName) {
    page::PageSequence seq = conv.pageSequence();
    if (headerFileName && conv.options().title.empty() && seq.master.header) {
        const std::u16string name = text::utf8ToUtf16(pathString(std::filesystem::u8path(path).stem()));
        for (inl::InlineRun& r : seq.master.header->para.runs) {
            for (size_t at; (at = r.text.find(u"{title}")) != std::u16string::npos;) r.text.replace(at, 7, name);
        }
    }
    return conv.layout(seq);
}

/// 版面の行の長さ（横組みは幅、縦組みは高さ）
float lineLengthOf(const page::PageMaster& m) {
    return verticalMaster(m) ? m.size.h - m.margin.top - m.margin.bottom : m.size.w - m.margin.inner - m.margin.outer;
}

/// 組んだ結果を文書に入れて索引を作る
void setLayout(Document& d, page::ContinuousDocument doc, float lineLength, bool interim) {
    auto vd = std::make_shared<ViewDoc>();
    vd->doc = std::move(doc);
    const auto t0 = Clock::now();
    vd->index = view::DocumentIndex(vd->doc);
    d.indexMs = msSince(t0);
    d.pageWidth = vd->doc.pageSize.w;
    d.pageHeight = vd->doc.pageSize.h;
    d.vertical = vd->doc.writingMode == WritingMode::VerticalRl;   // 縦組みの連続表示と、縦組みを 1 ページずつ並べたページ表示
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

/// dl から見出しのしおりを集める（Group の中も。変形は平行移動だけ足す）
void collectBookmarks(const std::vector<dl::Item>& items, float ox, float oy, std::vector<dl::Bookmark>& out) {
    for (const dl::Item& it : items) {
        if (const auto* bm = std::get_if<dl::Bookmark>(&it)) {
            dl::Bookmark b = *bm;
            b.pos.x += ox;
            b.pos.y += oy;
            out.push_back(std::move(b));
        } else if (const auto* g = std::get_if<dl::Group>(&it)) {
            collectBookmarks(g->children, ox + g->xform.dx, oy + g->xform.dy, out);
        }
    }
}

/**
 * 縦組みのページを右から左へ並べた 1 つの連続文書にする（1 ページ = ブロック 1 つ）。ブロックは右と上下に kPageGap の
 * 机を取り（最後のページは左にも）、紙をその中に置く。行送り方向の位置は右端からの距離で、縦組みの連続表示と同じに
 * 選択・検索・リンク・しおりが動く
 */
void layoutPagedRow(Document& d, std::vector<page::Page>& pages, float maxH) {
    page::ContinuousDocument doc;
    doc.writingMode = WritingMode::VerticalRl;
    const float docH = maxH + 2.0f * kPageGap;
    d.rowFirstPage.clear();
    double pos = 0.0;
    size_t headingNo = 0;
    for (size_t i = 0; i < pages.size(); ++i) {
        page::Page& pg = pages[i];
        const float pw = pg.dl.page.w, ph = pg.dl.page.h;
        page::BlockResult b;
        b.kind = page::BlockResult::Kind::Block;
        b.blockIndex = i;
        b.top = pos;
        b.height = pw + kPageGap + (i + 1 == pages.size() ? kPageGap : 0.0f);
        b.dl.page = Size{static_cast<Pt>(b.height), docH};
        d.rowFirstPage.push_back(static_cast<int>(i));
        const float ox = -(kPageGap + pw);          // 紙の左端（局所座標。右端が 0）
        const float oy = (docH - ph) * 0.5f;
        b.dl.addRect(Rect{ox, oy, pw, ph}, Color::rgb(255, 255, 255));   // 紙
        std::vector<dl::Bookmark> marks;
        collectBookmarks(pg.dl.items, 0.0f, 0.0f, marks);
        dl::Group g;
        g.xform = Matrix::translation(ox, oy);
        g.children = std::move(pg.dl.items);
        b.dl.items.push_back(std::move(g));
        for (page::PlacedParagraph pp : pg.paragraphs) {
            pp.origin.x += ox;
            pp.origin.y += oy;
            b.paragraphs.push_back(std::move(pp));
        }
        for (const dl::Bookmark& m : marks) {
            doc.headings.push_back(page::ContinuousHeading{m.title, m.level, i});
            // 行き先は見出しの行が右端に少し余白を残して見える位置（右端からの距離）
            const double along = kPageGap + pw - m.pos.x - 24.0;
            b.anchors.push_back(page::Anchor{"heading:" + std::to_string(headingNo++), static_cast<Pt>(std::max(0.0, along))});
        }
        pos += b.height;
        doc.blocks.push_back(std::move(b));
    }
    doc.height = pos;
    doc.pageSize = Size{static_cast<Pt>(pos), docH};
    d.paged = true;
    d.spread = false;
    d.pageCount = static_cast<int>(pages.size());
    setLayout(d, std::move(doc), maxH, false);
}

/**
 * ページに組み、ページを縦に並べた 1 つの連続文書にする（段 1 つ = ブロック 1 つ。段は 1 ページか見開きの 2 ページ）。
 * ブロックは上と左右に kPageGap の机を取り、紙（白の矩形）の上にページの dl を平行移動して載せる。段落の原点も同じだけ
 * ずらすので、選択・検索・リンクは連続モードと同じ仕組みで動く。見出しはページのしおり（dl::Bookmark）から作り、
 * "heading:N" の行き先を足す。
 * 見開き（spread。判型が縦置きのときだけ）は、cover なら本と同じく 1 ページ目を単独にして 2–3、4–5 … を組に、
 * そうでなければ 1–2、3–4 … を組にする。組の先のページを横組みは左、縦組みは右に置く（読む順）。単独の 1 ページ目は
 * 綴じ目の反対側（横組みは右、縦組みは左）、組で余った最後のページは先の側に置く
 */
void layoutPaged(Document& d, bool spread, bool cover, bool headerFileName) {
    const auto t0 = Clock::now();
    std::vector<page::Page> pages = layoutPages(*d.conv, d.path, headerFileName);
    d.layoutMs = msSince(t0);
    page::ContinuousDocument doc;
    float maxW = 0.0f, maxH = 0.0f;
    for (const page::Page& p : pages) {
        maxW = std::max(maxW, p.dl.page.w);
        maxH = std::max(maxH, p.dl.page.h);
    }
    spread = spread && maxH > maxW && pages.size() > 1;
    const bool rtl = d.baseMaster.writingMode != WritingMode::HorizontalTb;
    // 縦組み（右から左）を 1 ページずつ見るなら、ページを右から左へ並べて横へ送る（縦組みの連続表示と同じ座標。
    // ブロックの局所座標は x ∈ [−幅, 0]、位置は右端からの距離）。見開きは段を縦に並べる
    const bool row = !spread && d.baseMaster.writingMode == WritingMode::VerticalRl;
    if (row) {
        layoutPagedRow(d, pages, maxH);
        return;
    }
    const float docW = (spread ? 2.0f * maxW : maxW) + 2.0f * kPageGap;
    const float mid = docW * 0.5f;

    // 段に分ける: 各段のページ（並べる順ではなくページの順）
    std::vector<std::vector<size_t>> rows;
    for (size_t i = 0; i < pages.size(); ++i) {
        const size_t k = cover ? i + 1 : i;   // 組の先頭になるのは k が偶数のページ
        if (!spread || (cover && i == 0) || k % 2 == 0) rows.push_back({i});
        else rows.back().push_back(i);
    }
    d.rowFirstPage.clear();
    double pos = 0.0;
    size_t headingNo = 0;
    for (size_t r = 0; r < rows.size(); ++r) {
        page::BlockResult b;
        b.kind = page::BlockResult::Kind::Block;
        b.blockIndex = r;
        b.top = pos;
        float rowH = 0.0f;
        for (size_t i : rows[r]) rowH = std::max(rowH, pages[i].dl.page.h);
        b.height = rowH + kPageGap + (r + 1 == rows.size() ? kPageGap : 0.0f);
        b.dl.page = Size{docW, b.height};
        d.rowFirstPage.push_back(static_cast<int>(rows[r].front()));
        for (size_t slot = 0; slot < rows[r].size(); ++slot) {
            const size_t i = rows[r][slot];
            page::Page& pg = pages[i];
            const float pw = pg.dl.page.w, ph = pg.dl.page.h;
            float ox = (docW - pw) * 0.5f;
            if (spread) {
                // 組の先のページは読む順の先の側（横組みは左、縦組みは右）。単独の表紙は反対側。綴じ目（中央）に寄せる
                const bool coverPage = cover && i == 0;
                const bool first = slot == 0 && !coverPage;
                const bool right = rtl ? first : !first;
                ox = right ? mid : mid - pw;
            }
            const float oy = kPageGap;
            b.dl.addRect(Rect{ox, oy, pw, ph}, Color::rgb(255, 255, 255));   // 紙
            std::vector<dl::Bookmark> marks;
            collectBookmarks(pg.dl.items, 0.0f, 0.0f, marks);
            dl::Group g;
            g.xform = Matrix::translation(ox, oy);
            g.children = std::move(pg.dl.items);
            b.dl.items.push_back(std::move(g));
            for (page::PlacedParagraph pp : pg.paragraphs) {
                pp.origin.x += ox;
                pp.origin.y += oy;
                b.paragraphs.push_back(std::move(pp));
            }
            for (const dl::Bookmark& m : marks) {
                doc.headings.push_back(page::ContinuousHeading{m.title, m.level, r});
                b.anchors.push_back(page::Anchor{"heading:" + std::to_string(headingNo++), oy + m.pos.y});
            }
        }
        if (spread && rows[r].size() == 2) {
            b.dl.addRect(Rect{mid - 0.5f, kPageGap, 1.0f, rowH}, Color::rgb(0xC8, 0xC8, 0xC8));   // 綴じ目の線
        }
        pos += b.height;
        doc.blocks.push_back(std::move(b));
    }
    doc.height = pos;
    doc.pageSize = Size{docW, static_cast<Pt>(pos)};
    d.paged = true;
    d.spread = spread;
    d.pageCount = static_cast<int>(pages.size());
    setLayout(d, std::move(doc), maxW, false);
}

} // namespace

LoadOptions optionsForPath(const std::string& path, const LoadOptions& lo) {
    if (!isTextFile(std::filesystem::u8path(path))) return lo;
    LoadOptions r = lo;
    r.overrides.set("format", md::Value::makeString(lo.textFormat == "plain" ? "plain" : "text"));
    r.overrides.set("encoding", md::Value::makeString(lo.textEncoding));
    const bool vertical = lo.textWriting != "horizontal";
    r.overrides.set("writing", md::Value::makeString(vertical ? "vertical" : "horizontal"));
    // .txt の書字方向はテキストの設定で決める（表示ごとの本文の書字方向は効かせない）
    for (md::Value* m : {&r.scrollOverrides, &r.pageOverrides}) {
        auto& v = m->map;
        v.erase(std::remove_if(v.begin(), v.end(), [](const auto& kv) { return kv.first == "writing"; }), v.end());
    }
    return r;
}

md::Value effectiveOverrides(const LoadOptions& lo) {
    md::Value ov = lo.overrides;
    const md::Value& mode = lo.paged ? lo.pageOverrides : lo.scrollOverrides;
    if (mode.isMap()) {
        for (const auto& [k, v] : mode.map) ov.set(k, v);
    }
    return ov;
}

/// 全文を組み直す（幅を変えたとき。シェイピングはキャッシュから）
void relayoutFull(Document& d, const LoadOptions& lo) {
    if (d.paged) {
        layoutPaged(d, lo.spread, lo.spreadCover, lo.headerFileName);   // ページは判型の大きさで組むので、窓の幅には従わない
        return;
    }
    const page::PageMaster master = masterFor(d.baseMaster, lo);
    page::ContinuousOptions co;
    co.notes = lo.notes;
    const auto t0 = Clock::now();
    page::ContinuousDocument doc = d.conv->layoutContinuous(master, co);
    d.layoutMs = msSince(t0);
    d.paged = false;
    setLayout(d, std::move(doc), lineLengthOf(master), false);
}

/**
 * 見えている所だけ組み直す（ビューワー化検討.md §7.4）。位置 [y0, y1)（行送り方向）に掛かる Flow のブロックを前の結果の再開点から
 * 新しい幅で組み、ほかのブロックは高さを推定した空箱にする（段落のあるブロックは 高さ × 旧版面幅 / 新版面幅）。
 * 全文を組み直すまでのつなぎ。組んだ時間（ms）を返す
 */
double relayoutVisible(Document& d, const LoadOptions& lo, double y0, double y1) {
    if (d.paged) return 0.0;
    const page::ContinuousDocument& old = d.view->doc;
    const page::PageMaster master = masterFor(d.baseMaster, lo);
    const bool vertical = verticalMaster(master);
    const float newLine = lineLengthOf(master);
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
        nb.dl.page = vertical ? Size{nb.height, master.size.h} : Size{master.size.w, nb.height};
        pos += nb.height;
        doc.blocks.push_back(std::move(nb));
    }
    // 終端の余白（縦組みは左）
    doc.height = pos + (vertical ? master.margin.outer : master.margin.bottom);
    doc.pageSize = vertical ? Size{static_cast<Pt>(doc.height), master.size.h} : Size{master.size.w, static_cast<Pt>(doc.height)};
    setLayout(d, std::move(doc), newLine, true);
    return ms;
}

Document loadDocument(const std::string& path, const LoadOptions& loIn) {
    const LoadOptions lo = optionsForPath(path, loIn);
    Document d;
    d.text = isTextFile(std::filesystem::u8path(path));
    d.path = pathString(std::filesystem::absolute(std::filesystem::u8path(path)));
    std::string md;
    if (!md::readFileBytes(path, md)) throw std::runtime_error("cannot read " + path);
    if (isTableFile(std::filesystem::u8path(path))) {
        const text::DecodedText t = text::decodeText(md, text::encodingFromName(lo.textEncoding));
        d.encoding = text::encodingName(t.encoding);
        const std::string ext = std::filesystem::u8path(path).extension().string();
        const bool tab = ext == ".tsv" || ext == ".TSV" || ext == ".Tsv";
        d.table = std::make_shared<kzpocket::sdl::TableData>(
            kzpocket::sdl::MakeTable(kzpocket::sdl::ParseDelimited(t.utf8, tab ? '\t' : ','), lo.tableHeader));
        return d;
    }
    const auto abs = std::filesystem::u8path(d.path);

    auto t0 = Clock::now();
    // 開く文書は信頼できないものとして扱う（外部コマンドのハンドラ・文書の外のネットワークのパス・大きすぎるファイルを使わない）
    d.conv = std::make_shared<md::Converter>(md::Options{}, pathString(abs.parent_path()), effectiveOverrides(lo),
                                             md::Safety::untrusted());
    d.conv->convert(md);
    d.convertMs = msSince(t0);
    for (const std::string& w : d.conv->warnings()) logError("mdyomu: warning: " + w);
    if (const auto enc = d.conv->sourceEncoding()) d.encoding = text::encodingName(*enc);

    d.baseMaster = d.conv->pageSequence().master;
    if (lo.paged) {
        layoutPaged(d, lo.spread, lo.spreadCover, lo.headerFileName);
        return d;
    }
    // 連続モードは 1 段だけ（段組の文書はページ表示で見る）。縦組み（右から左）は縦組みのまま横へ送る
    if (d.baseMaster.writingMode == WritingMode::VerticalLr) logError("mdyomu: 左から右への縦組みは、連続表示では横組みで組みます");
    if (d.baseMaster.columns != 1) logError("mdyomu: 段組はページ表示で組みます。連続表示は 1 段で組みます");
    relayoutFull(d, lo);

    return d;
}

std::string exportPdf(const std::string& path, const LoadOptions& lo, const std::string& out) {
    if (isTableFile(std::filesystem::u8path(path))) return "CSV / TSV cannot be exported to PDF: " + path;
    try {
        LoadOptions plo = optionsForPath(path, lo);
        plo.paged = true;
        md::Value ov = effectiveOverrides(plo);
        // ビューワー向けの既定（リンクの URL を脚注に落とさない・色を付ける）は外して、文書の設定のまま PDF にする
        auto& m = ov.map;
        m.erase(std::remove_if(m.begin(), m.end(), [](const auto& kv) { return kv.first == "links" || kv.first == "link_color"; }),
                m.end());
        std::string md;
        if (!md::readFileBytes(path, md)) return "cannot read " + path;
        const auto abs = std::filesystem::absolute(std::filesystem::u8path(path));
        md::Converter conv(md::Options{}, pathString(abs.parent_path()), ov, md::Safety::untrusted());
        conv.convert(md);
        const std::vector<page::Page> pages = layoutPages(conv, path, plo.headerFileName);
        backend::PdfWriter w;
        if (!conv.options().title.empty()) w.setTitle(conv.options().title);
        if (!conv.options().author.empty()) w.setAuthor(conv.options().author);
        w.setCreator("mdyomu");
        for (const page::Page& p : pages) w.addPage(p.dl);
        for (const std::string& s : w.warnings()) logError("mdyomu: pdf: " + s);
        if (!w.save(out)) return "cannot write " + out;
        return {};
    } catch (const std::exception& ex) {
        return ex.what();
    }
}


} // namespace mdyomu
