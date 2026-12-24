#include "ui_layer.hpp"

#include <kzpocket/GlyphwareTextSource.h>
#include <kzpocket/PocketGpu.h>
#include <kzpocket/PocketView.h>
#include <limits>

#include <stdexcept>

#include "pocket_profile.h"
#include "sdl_mesh2d.hpp"

namespace mdyomu {
namespace {

void pocketLog(int level, const char* message) {
    if (level <= 1) SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "pocket: %s", message);
    else SDL_Log("pocket: %s", message);
}

bool loadFile(const std::string& path, std::vector<uint8_t>& out) {
    size_t size = 0;
    void* data = SDL_LoadFile(path.c_str(), &size);
    if (!data) return false;
    out.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
    SDL_free(data);
    return true;
}

} // namespace

UiLayer::UiLayer(SDL_Renderer* renderer, const std::string& pkb, const std::vector<std::string>& fonts) {
    std::vector<uint8_t> package;
    if (!loadFile(pkb, package)) throw std::runtime_error("cannot read UI package: " + pkb);

    std::vector<std::shared_ptr<glyphware::Face>> faces;
    for (const std::string& path : fonts) {
        std::vector<uint8_t> bytes;
        if (!loadFile(path, bytes)) continue;
        if (auto face = kzpocket::GlyphwareTextSource::OpenFace(std::move(bytes), path)) faces.push_back(face);
    }
    if (faces.empty()) throw std::runtime_error("no usable UI font");

    kzpocket::SetLogFunc(&pocketLog);
    text_ = std::make_unique<kzpocket::GlyphwareTextSource>(std::move(faces));
    view_ = std::make_unique<kzpocket::PocketView>(KZPOCKET_PROFILE(pocket_profile), text_.get(), std::move(package),
                                                   kzpocket::PocketView::FlushFunc{}, sdlMesh2DApi(renderer));
    // 背景を塗らない（本文の上に重ねる）
    view_->SetTransparent(true);
}

UiLayer::~UiLayer() {
    view_.reset();
    text_.reset();
}

bool UiLayer::setState(const nlohmann::json& value) {
    std::string line = nlohmann::json{{"type", "state"}, {"value", value}}.dump();
    if (line == lastState_) return false;
    view_->Post(line);
    lastState_ = std::move(line);
    return true;
}

void UiLayer::setPointer(float x, float y, bool down) { view_->SetPointer(x, y, down); }

void UiLayer::addScroll(float dx, float dy) { view_->AddScroll(dx, dy); }

float UiLayer::textWidth(const std::string& utf8, uint32_t slot) const {
    if (utf8.empty()) return 0.0f;
    float w = 0.0f, h = 0.0f;
    text_->Measure(utf8, slot, 0.0f, std::numeric_limits<float>::quiet_NaN(), w, h);
    return w;
}

bool UiLayer::tick() { return view_->Tick(); }

void UiLayer::draw(float scale) { view_->DrawGpu(0.0f, 0.0f, scale); }

bool UiLayer::receive(nlohmann::json& command) {
    std::string line;
    while (view_->Receive(line)) {
        nlohmann::json j = nlohmann::json::parse(line, nullptr, false);
        if (j.is_discarded() || !j.is_object()) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "ui: bad message: %s", line.c_str());
            continue;
        }
        command = std::move(j);
        return true;
    }
    return false;
}

} // namespace mdyomu
