#include "platform/font_book.h"

#include <unistd.h>

#include <mutex>
#include <string_view>

namespace claquete::platform {
namespace {

struct Files {
    std::string_view id;
    std::vector<const char*> regular, bold;
};

const std::vector<Files>& files() {
    static const std::vector<Files> all{
        {"sans", {"/system/fonts/Roboto-Regular.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"}, {"/system/fonts/Roboto-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"}},
        {"serif", {"/system/fonts/NotoSerif-Regular.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf"}, {"/system/fonts/NotoSerif-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"}},
        {"mono", {"/system/fonts/DroidSansMono.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"}, {}},
        {"script", {"/system/fonts/DancingScript-Regular.ttf"}, {"/system/fonts/DancingScript-Bold.ttf"}},
        {"hand", {"/system/fonts/ComingSoon.ttf"}, {}},
        {"caps", {"/system/fonts/CarroisGothicSC-Regular.ttf"}, {}},
        {"typewriter", {"/system/fonts/CutiveMono.ttf"}, {}},
    };
    return all;
}

// For what the font itself lacks: emoji, Chinese, Japanese, Korean, and the scripts of India and Arabia.
constexpr const char* kFallbacks[] = {
    "/system/fonts/Roboto-Regular.ttf",
    "/system/fonts/NotoColorEmoji.ttf",
    "/system/fonts/NotoSansCJK-Regular.ttc",
    "/system/fonts/NotoNaskhArabicUI-Regular.ttf",
    "/system/fonts/NotoSansDevanagari-VF.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf",
};

// The font library is one for the whole program, and only one thread at a time may open, draw and close.
std::mutex& library() {
    static std::mutex mutex;
    return mutex;
}

const char* firstThatExists(const std::vector<const char*>& paths) {
    for (const char* path : paths) {
        if (::access(path, R_OK) == 0) return path;
    }
    return nullptr;
}

}  // namespace

FontBook::~FontBook() {
    const std::lock_guard lock(library());
    fonts_.clear();
}

TTF_Font* FontBook::font(const Face& face) {
    if (const auto found = fonts_.find(face); found != fonts_.end()) return found->second.font.get();
    const std::lock_guard lock(library());
    const Files* family = &files().front();
    for (const Files& candidate : files()) {
        if (candidate.id == face.id) family = &candidate;
    }
    const char* bold = face.bold ? firstThatExists(family->bold) : nullptr;
    const char* path = bold != nullptr ? bold : firstThatExists(family->regular);
    if (path == nullptr) path = firstThatExists(files().front().regular);

    // Animated sizes would fill the memory with fonts.
    constexpr size_t kMostFonts = 40;
    if (fonts_.size() >= kMostFonts) fonts_.clear();
    Opened& opened = fonts_[face];
    if (path == nullptr) return nullptr;
    opened.font.reset(TTF_OpenFont(path, static_cast<float>(face.pixels)));
    if (!opened.font) return nullptr;
    int style = TTF_STYLE_NORMAL;
    if (face.bold && bold == nullptr) style |= TTF_STYLE_BOLD;
    if (face.italic) style |= TTF_STYLE_ITALIC;
    TTF_SetFontStyle(opened.font.get(), static_cast<TTF_FontStyleFlags>(style));
    TTF_SetFontHinting(opened.font.get(), TTF_HINTING_LIGHT);
    if (face.outline > 0) TTF_SetFontOutline(opened.font.get(), face.outline);
    for (const char* fallback : kFallbacks) {
        if (fallback == path || ::access(fallback, R_OK) != 0) continue;
        FontHandle font(TTF_OpenFont(fallback, static_cast<float>(face.pixels)));
        if (!font) continue;
        if (face.outline > 0) TTF_SetFontOutline(font.get(), face.outline);
        if (TTF_AddFallbackFont(opened.font.get(), font.get())) opened.fallbacks.push_back(std::move(font));
    }
    return opened.font.get();
}

int FontBook::width(const Face& face, std::string_view text) {
    TTF_Font* opened = font(face);
    if (opened == nullptr || text.empty()) return 0;
    const std::lock_guard lock(library());
    int width = 0;
    TTF_GetStringSize(opened, text.data(), text.size(), &width, nullptr);
    return width;
}

int FontBook::height(const Face& face) {
    TTF_Font* opened = font(face);
    return opened == nullptr ? face.pixels : TTF_GetFontHeight(opened);
}

size_t FontBook::fit(const Face& face, std::string_view text, int width) {
    TTF_Font* opened = font(face);
    if (opened == nullptr || text.empty() || width <= 0) return 0;
    const std::lock_guard lock(library());
    int measured = 0;
    size_t length = 0;
    TTF_MeasureString(opened, text.data(), text.size(), width, &measured, &length);
    return length;
}

SurfaceHandle FontBook::render(const Face& face, std::string_view text, SDL_Color color) {
    TTF_Font* opened = font(face);
    if (opened == nullptr || text.empty()) return nullptr;
    const std::lock_guard lock(library());
    SurfaceHandle surface(TTF_RenderText_Blended(opened, text.data(), text.size(), color));
    if (!surface || surface->format == SDL_PIXELFORMAT_RGBA32) return surface;
    return SurfaceHandle(SDL_ConvertSurface(surface.get(), SDL_PIXELFORMAT_RGBA32));
}

}  // namespace claquete::platform
