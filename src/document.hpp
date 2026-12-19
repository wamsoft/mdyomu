// 文書: Markdown を読んで連続モードで組み、索引を作る。幅を変えての組み直し（全文・見えている所だけ）
// （jtypeset の tools/viewer/main.cpp から移したもの）
#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "md_convert.hpp"
#include "typeset/view/document_view.hpp"

namespace mdyomu {

using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point t0);
std::string pathString(const std::filesystem::path& p);
void logError(const std::string& s);

/// 組んだ文書と索引（索引は doc を指すので動かさない。shared_ptr で持つ）
struct ViewDoc {
    typeset::page::ContinuousDocument doc;
    typeset::view::DocumentIndex index;
};

struct LoadOptions {
    typeset::md::Value overrides = typeset::md::Value::makeMap();
    float widthPt = 0.0f;       ///< 組む行長（0 = 判型の版面幅）
    float pageWidthPt = 0.0f;   ///< 判型の幅を置き換える（窓の幅に組み直す、リフロー）
    typeset::page::NotePlacement notes = typeset::page::NotePlacement::End;
    bool paged = false;         ///< ページ単位で組む（判型のページを縦に並べる。縦書き・段組もこちら）
    bool spread = false;        ///< ページ表示を見開きにする（縦置きの判型のときだけ）
    bool spreadCover = true;    ///< 見開きで 1 ページ目を単独にする（本の並び）。false なら 1–2、3–4 … と組む
    typeset::md::Value pageOverrides = typeset::md::Value::makeMap();   ///< ページで組むときだけ足す設定（writing・paper）
    // プレーンテキスト（.txt）だけに効く設定。縦書きは連続表示では組めないので、ページ表示で組む
    std::string textFormat = "text";        ///< text（ルビ・傍点などの記法を読む）/ plain（そのまま）
    std::string textWriting = "vertical";   ///< vertical / horizontal
    std::string textEncoding = "auto";      ///< auto / utf-8 / shift_jis / utf-16le / utf-16be（文書ごとに選び直す）
};

/// path の文書を組むときの設定（.txt ならテキストの設定を overrides に入れ、縦書きならページ表示にする）
LoadOptions optionsForPath(const std::string& path, const LoadOptions& lo);

constexpr float kPageGap = 16.0f;   ///< ページ表示のページの間（pt）

struct Document {
    std::string path;                                  ///< 絶対パス（UTF-8）
    std::shared_ptr<typeset::md::Converter> conv;      ///< 組み直しに使う（Flow とシェイピングのキャッシュを持つ）
    typeset::page::PageMaster baseMaster;              ///< 設定の判型（幅を置き換える前）
    std::shared_ptr<const ViewDoc> view;
    float pageWidth = 0.0f;
    float lineLength = 0.0f;                           ///< 版面の幅（pt）
    double contentHeight = 0.0;
    bool interim = false;
    bool paged = false;                                ///< ページ単位で組んだ（ブロック 1 つ = 1 ページ）
    int pageCount = 0;
    bool text = false;                                 ///< プレーンテキスト（.txt）
    std::string encoding;                              ///< .txt の文字コード（判定したもの、または選んだもの）
    bool spread = false;                               ///< 見開きで並べた（縦組みなら右から左へ）
    std::vector<int> rowFirstPage;                     ///< ブロック（段）ごとの最初のページ（0 始まり）                              ///< 見えている所だけ組み直した途中の文書（ほかは推定の高さの空箱）
    size_t items = 0;
    size_t blocks = 0;
    double convertMs = 0.0;
    double layoutMs = 0.0;
    double indexMs = 0.0;

    std::string fileName() const;
};

/// 設定の判型の幅を置き換える
typeset::page::PageMaster masterFor(const typeset::page::PageMaster& base, const LoadOptions& lo);
/// 全文を組み直す（幅を変えたとき。シェイピングはキャッシュから）
void relayoutFull(Document& d, const LoadOptions& lo);
/// 文書座標 [y0, y1) に掛かるブロックだけを新しい幅で組み、ほかは高さを推定した空箱にする。組んだ時間（ms）を返す
double relayoutVisible(Document& d, const LoadOptions& lo, double y0, double y1);
/// 読んで組む（path は UTF-8）
Document loadDocument(const std::string& path, const LoadOptions& lo);
/// 組むときの上書き（ページで組むなら pageOverrides も足す）
typeset::md::Value effectiveOverrides(const LoadOptions& lo);
/// ページに組んで PDF に書き出す（ページ表示の設定で）。失敗したら理由を返す
std::string exportPdf(const std::string& path, const LoadOptions& lo, const std::string& out);

} // namespace mdyomu
