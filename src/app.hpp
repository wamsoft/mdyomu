// 窓とメインループ: 本文（タイル）を帯の間に描き、その上にまわりの UI（PocketJS）を重ねる
#pragma once

#include <string>
#include <vector>

#include "document.hpp"
#include "library.hpp"

namespace mdyomu {

struct AppOptions {
    std::string input;           ///< 開く文書（UTF-8）
    std::string folder;          ///< 開くフォルダかインデックス（UTF-8。input が空ならその中の最初の文書を開く）
    LoadOptions load;
    float zoom = 1.0f;
    bool reflow = true;          ///< 窓の幅で組み直す
    Settings defaults;           ///< 設定の既定（組み込みの既定 + mdyomu.json の "defaults"）
    std::string prefDir;         ///< 状態（state.json）を置くフォルダ（空 = SDL_GetPrefPath。配置版は portable.txt の隣の settings/）
    std::string find;            ///< 起動時に検索する文字列
    bool findList = false;       ///< 起動時に検索結果の一覧を出す
    std::vector<std::pair<std::string, std::string>> settings;   ///< 起動時に変える設定（--setting KEY=VALUE。保存しない画面の確認用）
    std::string panel;           ///< 起動時に出す欄（pdf = PDF の欄、help = 使い方）
    std::string settingsTab;     ///< 起動時に設定のダイアログをこのタブで出す（view / page / text / system。スナップショット用）
    std::string lang;            ///< UI の言語（auto / ja / en。空 = 設定のまま）
    std::string theme;           ///< 配色（light / sepia / dark。空 = 設定のまま）
    bool page = false;           ///< ページ単位で表示する
    bool spread = false;         ///< 見開き
    bool spreadPair = false;     ///< 見開きを 1 ページ目から組にする
    std::string exportPdf;       ///< 窓を出さずに PDF に書き出す
    bool welcome = false;        ///< input は既定の文書（ようこそ）。英語なら welcome.en.md に替える
    std::string uiPackage;       ///< UI のパッケージ（.pkb）
    std::vector<std::string> uiFonts;
    // 窓を出さずに確かめる（メモリ上の面に描いて PNG にする）
    std::string snapshot;
    int viewW = 1280, viewH = 800;   ///< --snapshot の窓の大きさ（ポイント）
    bool dpiScale = true;            ///< false（--no-dpi-scale）: OS の表示の倍率を使わない（1 論理 px = 窓の 1 単位）
    float forceScale = 0.0f;         ///< > 0（--scale N）: OS の倍率の代わりにこの倍率で出す（100% の画面で HiDPI を試す）
    double scroll = 0.0;             ///< --snapshot の表示位置（文書の pt）
};

int runApp(const AppOptions& options);

} // namespace mdyomu
