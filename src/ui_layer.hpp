// まわりの UI（PocketJS の .pkb を kzpocket の PocketView で動かし、SDL_Renderer へ描く）
//
// 論理画面はホスト契約の最大の大きさ（host/pocket.host.json）で、UI の根の箱を窓の大きさ（state の width / height、
// 単位は窓のポイント）にする。背景は塗らない（透過）ので、本文の上に重ねて描く。
// アプリ → UI は状態を丸ごと（{"type":"state","value":…}）、UI → アプリは JSON 1 行の操作
#pragma once

#include <memory>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

namespace kzpocket {
class PocketView;
class GlyphwareTextSource;
} // namespace kzpocket

namespace mdyomu {

class UiLayer {
public:
    /// pkb: UI のパッケージ。fonts: UI の文字のフォント（先頭が主、残りはフォールバック。開けないものは飛ばす）
    UiLayer(SDL_Renderer* renderer, const std::string& pkb, const std::vector<std::string>& fonts);
    ~UiLayer();
    UiLayer(const UiLayer&) = delete;
    UiLayer& operator=(const UiLayer&) = delete;

    /// 状態を送る（前に送ったものと同じなら送らない）。送ったら true
    bool setState(const nlohmann::json& value);

    /// マウス（窓のポイント）。押していなくても毎フレーム渡す
    void setPointer(float x, float y, bool down);
    /// ホイール（ポイント。y が正で内容の終わり側へ）
    void addScroll(float dx, float dy);

    /// UI の文字の幅（論理 px。既定は text-sm）
    float textWidth(const std::string& utf8, uint32_t slot = 1) const;

    /// 1 フレーム進める（1/60 秒）
    bool tick();
    /// 今の描画先へ scale 倍（窓の画素密度）で描く
    void draw(float scale);
    /// UI から届いた操作（無ければ false）
    bool receive(nlohmann::json& command);

private:
    std::unique_ptr<kzpocket::GlyphwareTextSource> text_;
    std::unique_ptr<kzpocket::PocketView> view_;
    std::string lastState_;
};

} // namespace mdyomu
