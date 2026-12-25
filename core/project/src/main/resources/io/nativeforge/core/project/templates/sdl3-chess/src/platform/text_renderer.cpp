#include "platform/text_renderer.h"

#include <cmath>
#include <span>

namespace nightfile::platform {
namespace {

constexpr const char* kRegularFonts[] = {
    "/system/fonts/Roboto-Regular.ttf",  // Android
    "/system/fonts/NotoSans-Regular.ttf",
    "/system/fonts/DroidSans.ttf",
    "/usr/share/fonts/truetype/roboto/unhinted/RobotoTTF/Roboto-Regular.ttf",  // Linux
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/System/Library/Fonts/Supplemental/Arial.ttf",  // macOS
    "C:/Windows/Fonts/segoeui.ttf",                  // Windows
};

constexpr const char* kBoldFonts[] = {
    "/system/fonts/Roboto-Medium.ttf",
    "/system/fonts/Roboto-Bold.ttf",
    "/system/fonts/NotoSans-Bold.ttf",
    "/system/fonts/DroidSans-Bold.ttf",
    "/usr/share/fonts/truetype/roboto/unhinted/RobotoTTF/Roboto-Medium.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
    "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
    "C:/Windows/Fonts/segoeuib.ttf",
};

struct FontSpec {
    float size;  // in layout units
    bool isBold;
};

/// In the order of ui::TextStyle.
constexpr std::array<FontSpec, 5> kFontSpecs{{{11.5F, false}, {14, false}, {14.5F, true}, {19, true}, {25, true}}};

constexpr std::size_t kCacheLimit = 256;

FontHandle openFirst(std::span<const char* const> paths, float size) {
    for (const char* path : paths) {
        if (!SDL_GetPathInfo(path, nullptr)) continue;
        if (TTF_Font* font = TTF_OpenFont(path, size)) return FontHandle(font);
    }
    return nullptr;
}

FontHandle openFont(const FontSpec& spec, float unit) {
    const float size = std::round(spec.size * unit);
    if (spec.isBold) {
        if (FontHandle bold = openFirst(kBoldFonts, size)) return bold;
    }
    FontHandle regular = openFirst(kRegularFonts, size);
    if (regular && spec.isBold) TTF_SetFontStyle(regular.get(), TTF_STYLE_BOLD);
    return regular;
}

float alignedX(const ui::Rect& rect, float width, ui::Align align) {
    switch (align) {
        case ui::Align::Left: return rect.x;
        case ui::Align::Center: return rect.center().x - width / 2;
        case ui::Align::Right: return rect.right() - width;
    }
    return rect.x;
}

}  // namespace

TextRenderer::TextRenderer(SDL_Renderer* renderer, float unit) : engine_(TTF_CreateRendererTextEngine(renderer)) {
    for (std::size_t index = 0; index < fonts_.size(); ++index) fonts_[index] = openFont(kFontSpecs[index], unit);
    if (!fonts_.front()) SDL_Log("No system font was found: the program has no text");
}

float TextRenderer::width(std::string_view text, ui::TextStyle style) const {
    int width = 0;
    int height = 0;
    if (font(style) != nullptr && !text.empty()) TTF_GetStringSize(font(style), text.data(), text.size(), &width, &height);
    return static_cast<float>(width);
}

void TextRenderer::draw(std::string_view text, const ui::Rect& rect, ui::TextStyle style, ui::Rgba color, ui::Align align) {
    if (text.empty() || font(style) == nullptr) return;
    const std::string shown = fitted(text, style, rect.width);
    TTF_Text* laidOut = layOut(shown, style);
    if (laidOut == nullptr) return;
    int width = 0;
    int height = 0;
    TTF_GetTextSize(laidOut, &width, &height);
    TTF_SetTextColor(laidOut, color.red, color.green, color.blue, color.alpha);
    const float x = alignedX(rect, static_cast<float>(width), align);
    const float y = rect.center().y - static_cast<float>(height) / 2;
    TTF_DrawRendererText(laidOut, std::round(x), std::round(y));
}

std::string TextRenderer::fitted(std::string_view text, ui::TextStyle style, float maxWidth) const {
    if (width(text, style) <= std::ceil(maxWidth)) return std::string(text);
    constexpr std::string_view kEllipsis = "\u2026";
    const float room = maxWidth - width(kEllipsis, style);
    std::size_t length = 0;
    int measured = 0;
    if (room > 0) TTF_MeasureString(font(style), text.data(), text.size(), static_cast<int>(room), &measured, &length);
    return std::string(text.substr(0, length)).append(kEllipsis);
}

TTF_Text* TextRenderer::layOut(const std::string& text, ui::TextStyle style) {
    const std::string key = static_cast<char>('0' + static_cast<int>(style)) + text;
    CachedText& cached = cache_[key];
    if (!cached.text) cached.text.reset(TTF_CreateText(engine_.get(), font(style), text.data(), text.size()));
    cached.lastFrame = frame_;
    return cached.text.get();
}

void TextRenderer::endFrame() {
    if (cache_.size() > kCacheLimit) {
        std::erase_if(cache_, [this](const auto& entry) { return entry.second.lastFrame != frame_; });
    }
    ++frame_;
}

}  // namespace nightfile::platform
