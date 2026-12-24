// 文書: Markdown を読んで連続モードで組み、索引を作る。幅を変えての組み直し（全文・見えている所だけ）。
// 縦組みの文書は連続モードも縦組みで組む（右から左へ並び、横へ送って読む。窓の高さで組み直す）
// （jtypeset の tools/viewer/main.cpp から移したもの）
#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <kzpocket/sdl/TableView.h>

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
    float pageWidthPt = 0.0f;   ///< 判型の幅を置き換える（窓の幅に組み直す、リフロー。横組み）
    float pageHeightPt = 0.0f;  ///< 判型の高さを置き換える（窓の高さに組み直す、リフロー。縦組み）
    typeset::page::NotePlacement notes = typeset::page::NotePlacement::End;
    bool paged = false;         ///< ページ単位で組む（判型のページを縦に並べる。段組はこちら）
    bool spread = false;        ///< ページ表示を見開きにする（縦置きの判型のときだけ）
    bool spreadCover = true;    ///< 見開きで 1 ページ目を単独にする（本の並び）。false なら 1–2、3–4 … と組む
    typeset::md::Value scrollOverrides = typeset::md::Value::makeMap(); ///< 連続表示で組むときだけ足す設定（本文の大きさ・書体・書字方向など）
    typeset::md::Value pageOverrides = typeset::md::Value::makeMap();   ///< ページで組むときだけ足す設定（判型・余白・段組・柱・ノンブル）
    bool headerFileName = false;  ///< 柱を出す設定で、文書に題名が無ければファイル名を柱にする
    // プレーンテキスト（.txt）だけに効く設定
    std::string textFormat = "text";        ///< text（ルビ・傍点などの記法を読む）/ plain（そのまま）
    std::string textWriting = "vertical";   ///< vertical / horizontal
    bool tableHeader = true;    ///< .csv / .tsv の 1 行目を見出しにする（文書ごと）
    std::string textEncoding = "auto";      ///< auto / utf-8 / shift_jis / utf-16le / utf-16be（文書ごとに選び直す）
};

/// path の文書を組むときの設定（.txt ならテキストの設定を overrides に入れる）
LoadOptions optionsForPath(const std::string& path, const LoadOptions& lo);

constexpr float kPageGap = 16.0f;   ///< ページ表示のページの間（pt）

struct Document {
    std::string path;                                  ///< 絶対パス（UTF-8）
    std::shared_ptr<const kzpocket::sdl::TableData> table;   ///< 表（.csv / .tsv）。このとき view は空で、組版はしない
    std::shared_ptr<typeset::md::Converter> conv;      ///< 組み直しに使う（Flow とシェイピングのキャッシュを持つ）
    typeset::page::PageMaster baseMaster;              ///< 設定の判型（幅を置き換える前）
    std::shared_ptr<const ViewDoc> view;
    float pageWidth = 0.0f;                            ///< 文書の幅（縦組みの連続表示では横に送る長さ）
    float pageHeight = 0.0f;                           ///< 文書の高さ（縦組みの連続表示では判型の高さ）
    float lineLength = 0.0f;                           ///< 版面の行の長さ（pt。横組みは幅、縦組みは高さ）
    double contentHeight = 0.0;                        ///< 行送り方向の長さ（縦組みの連続表示では横幅）
    bool vertical = false;                             ///< 縦組みの連続表示（ブロックが右から左へ並ぶ。文書座標の x は負）
    bool interim = false;
    bool paged = false;                                ///< ページ単位で組んだ（ブロック 1 つ = 1 ページ）
    int pageCount = 0;
    bool text = false;                                 ///< プレーンテキスト（.txt）
    std::string encoding;                              ///< .txt・表の文字コード（判定したもの、または選んだもの）
    bool spread = false;                               ///< 見開きで並べた（縦組みなら右から左へ）
    std::vector<int> rowFirstPage;                     ///< ブロック（段）ごとの最初のページ（0 始まり）                              ///< 見えている所だけ組み直した途中の文書（ほかは推定の高さの空箱）
    size_t items = 0;
    size_t blocks = 0;
    double convertMs = 0.0;
    double layoutMs = 0.0;
    double indexMs = 0.0;

    bool opened() const { return view || table; }
    std::string fileName() const;
};

/// 設定の判型の幅を置き換える
typeset::page::PageMaster masterFor(const typeset::page::PageMaster& base, const LoadOptions& lo);
/// 全文を組み直す（幅を変えたとき。シェイピングはキャッシュから）
void relayoutFull(Document& d, const LoadOptions& lo);
/// 位置 [y0, y1)（行送り方向）に掛かるブロックだけを新しい幅で組み、ほかは高さを推定した空箱にする。組んだ時間（ms）を返す
double relayoutVisible(Document& d, const LoadOptions& lo, double y0, double y1);
/// 読んで組む（path は UTF-8）
Document loadDocument(const std::string& path, const LoadOptions& lo);
/// 組むときの上書き（ページで組むなら pageOverrides も足す）
typeset::md::Value effectiveOverrides(const LoadOptions& lo);
/// ページに組んで PDF に書き出す（ページ表示の設定で）。失敗したら理由を返す
std::string exportPdf(const std::string& path, const LoadOptions& lo, const std::string& out);

} // namespace mdyomu
