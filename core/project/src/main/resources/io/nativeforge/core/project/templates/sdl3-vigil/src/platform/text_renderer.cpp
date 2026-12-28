#include "platform/text_renderer.h"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <span>
#include <stdexcept>

namespace vigil::platform {
namespace {

constexpr const char* kTextFiles[] = {
    "/system/fonts/Roboto-Regular.ttf",  // Android
    "/system/fonts/NotoSans-Regular.ttf",
    "/usr/share/fonts/truetype/roboto/unhinted/RobotoTTF/Roboto-Regular.ttf",  // Linux
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    "/System/Library/Fonts/Helvetica.ttc",  // macOS
};
// For codes, where 0 and O must not look the same.
constexpr const char* kCodeFiles[] = {
    "/system/fonts/DroidSansMono.ttf",
    "/system/fonts/NotoSansMono-Regular.ttf",
    "/system/fonts/CutiveMono.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    "/System/Library/Fonts/Menlo.ttc",
};

struct Look {
    float size;  // layout units
    bool isCode;
};
constexpr Look kLooks[ui::kFonts] = {{12, false}, {14.5f, false}, {18, false}, {30, true}, {13, true}};  // in the order of ui::Font
constexpr float kDebugCharacter = 8;               // pixels
constexpr size_t kMostStrings = 600;

bool isContinuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

// The last place at or before `at` where a character begins.
size_t characterStart(std::string_view text, size_t at) {
    while (at > 0 && at < text.size() && isContinuation(text[at])) at--;
    return at;
}

FontHandle openFirst(std::span<const char* const> paths, float size) {
    for (const char* path : paths) {
        if (::access(path, R_OK) != 0) continue;
        if (FontHandle font{TTF_OpenFont(path, std::round(size))}) return font;
    }
    return nullptr;
}

}  // namespace

TextRenderer::TextRenderer(SDL_Renderer* renderer, float unit) : renderer_(renderer), unit_(unit), engine_(TTF_CreateRendererTextEngine(renderer)) {
    if (!engine_) throw std::runtime_error(SDL_GetError());
    for (size_t i = 0; i < fonts_.size(); i++) {
        const float size = kLooks[i].size * unit;
        if (kLooks[i].isCode) fonts_[i] = openFirst(kCodeFiles, size);
        if (!fonts_[i]) fonts_[i] = openFirst(kTextFiles, size);
    }
    if (!fonts_[0]) SDL_Log("No font file found: using SDL's debug font");
}

float TextRenderer::debugScale(ui::Font font) const {
    return std::max(1.0f, std::round(kLooks[static_cast<size_t>(font)].size * unit_ / kDebugCharacter));
}

float TextRenderer::height(ui::Font which) const {
    if (TTF_Font* font = fontOf(which)) return static_cast<float>(TTF_GetFontHeight(font));
    return kDebugCharacter * debugScale(which);
}

float TextRenderer::width(ui::Font which, std::string_view text) const {
    if (text.empty()) return 0;
    if (TTF_Font* font = fontOf(which)) {
        int w = 0, h = 0;
        TTF_GetStringSize(font, text.data(), text.size(), &w, &h);
        return static_cast<float>(w);
    }
    const auto characters = std::count_if(text.begin(), text.end(), [](char c) { return !isContinuation(c); });
    return static_cast<float>(characters) * kDebugCharacter * debugScale(which);
}

size_t TextRenderer::fitLength(ui::Font which, std::string_view text, float width) const {
    if (width <= 0 || text.empty()) return 0;
    if (TTF_Font* font = fontOf(which)) {
        int measured = 0;
        size_t length = 0;
        TTF_MeasureString(font, text.data(), text.size(), static_cast<int>(width), &measured, &length);
        return length >= text.size() ? text.size() : characterStart(text, length);
    }
    const auto characters = static_cast<size_t>(width / (kDebugCharacter * debugScale(which)));
    size_t at = 0;
    for (size_t n = 0; at < text.size() && n < characters; n++) {
        do at++;
        while (at < text.size() && isContinuation(text[at]));
    }
    return at;
}

void TextRenderer::draw(ui::Font which, std::string_view text, ui::Point topLeft, ui::Color color) {
    if (text.empty()) return;
    const ui::Point at{std::round(topLeft.x), std::round(topLeft.y)};
    TTF_Font* font = fontOf(which);
    if (font == nullptr) {
        drawDebug(which, std::string(text), at, color);
        return;
    }
    std::string key(1, static_cast<char>('0' + static_cast<int>(which)));
    key += text;
    const auto [slot, isNew] = shaped_.try_emplace(std::move(key));
    if (isNew) slot->second.text.reset(TTF_CreateText(engine_.get(), font, text.data(), text.size()));
    slot->second.frame = frame_;
    TTF_Text* shaped = slot->second.text.get();
    if (shaped == nullptr) return;
    TTF_SetTextColor(shaped, color.r, color.g, color.b, color.a);
    TTF_DrawRendererText(shaped, at.x, at.y);
}

void TextRenderer::drawDebug(ui::Font which, const std::string& text, ui::Point at, ui::Color color) const {
    const float scale = debugScale(which);
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    SDL_SetRenderScale(renderer_, scale, scale);
    SDL_RenderDebugText(renderer_, at.x / scale, at.y / scale, text.c_str());
    SDL_SetRenderScale(renderer_, 1, 1);
}

void TextRenderer::endFrame() {
    if (shaped_.size() > kMostStrings) {
        std::erase_if(shaped_, [this](const auto& entry) { return entry.second.frame < frame_; });
    }
    frame_++;
}

}  // namespace vigil::platform
