#include "platform/text_renderer.h"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "base/utf8.h"

namespace inode::platform {
namespace {

// Monospaced first: columns of sizes and permissions line up, and it looks like a tool.
constexpr const char* kFontFiles[] = {
    "/system/fonts/DroidSansMono.ttf",  // Android
    "/system/fonts/NotoSansMono-Regular.ttf",
    "/system/fonts/CutiveMono.ttf",
    "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Regular.ttf",  // Linux
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    "/System/Library/Fonts/Menlo.ttc",  // macOS
    "/system/fonts/Roboto-Regular.ttf",
};

// For characters the main font lacks: accents, Chinese, Japanese, Korean.
constexpr const char* kFallbackFiles[] = {
    "/system/fonts/Roboto-Regular.ttf",
    "/system/fonts/NotoSansCJK-Regular.ttc",
    "/system/fonts/DroidSansFallback.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
};
constexpr size_t kMostFallbacks = 2;

constexpr float kSizes[] = {11.5f, 14.0f, 18.0f};  // Small, Body, Title, in layout units
constexpr float kDebugCharacter = 8;               // pixels
constexpr size_t kMostStrings = 600;

bool isContinuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

}  // namespace

TextRenderer::TextRenderer(SDL_Renderer* renderer, float unit) : renderer_(renderer), unit_(unit), engine_(TTF_CreateRendererTextEngine(renderer)) {
    if (!engine_) throw std::runtime_error(SDL_GetError());
    for (const char* path : kFontFiles) {
        fonts_ = openFamily(path);
        if (fonts_[0]) break;
    }
    if (fonts_[0]) addFallbacks();
    else SDL_Log("No font file found: using SDL's debug font");
}

TextRenderer::Family TextRenderer::openFamily(const char* path) const {
    Family family;
    if (::access(path, R_OK) != 0) return family;
    for (size_t i = 0; i < kFonts; i++) {
        family[i].reset(TTF_OpenFont(path, std::round(kSizes[i] * unit_)));
        if (!family[i]) return {};
    }
    return family;
}

void TextRenderer::addFallbacks() {
    for (const char* path : kFallbackFiles) {
        if (fallbacks_.size() == kMostFallbacks) return;
        Family family = openFamily(path);
        if (!family[0]) continue;
        for (size_t i = 0; i < kFonts; i++) TTF_AddFallbackFont(fonts_[i].get(), family[i].get());
        fallbacks_.push_back(std::move(family));
    }
}

float TextRenderer::debugScale(ui::Font font) const {
    return std::max(1.0f, std::round(kSizes[static_cast<size_t>(font)] * unit_ / kDebugCharacter));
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
        return length >= text.size() ? text.size() : utf8Start(text, length);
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

}  // namespace inode::platform
