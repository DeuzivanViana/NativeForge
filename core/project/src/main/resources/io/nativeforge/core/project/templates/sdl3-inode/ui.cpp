// Fonts and text cache, shapes, tap targets and pointer gestures.
#include "ui.h"

#include <unistd.h>

#include <algorithm>
#include <cmath>

#include "common.h"

namespace inode::ui {

SDL_Color withAlpha(SDL_Color color, float alpha) {
    color.a = static_cast<Uint8>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
    return color;
}

// ---------------------------------------------------------------- text

namespace {

// Monospaced first: columns of sizes and permissions line up, and it looks like a tool.
const char* const kFontFiles[] = {
    "/system/fonts/DroidSansMono.ttf",  // Android
    "/system/fonts/NotoSansMono-Regular.ttf",
    "/system/fonts/CutiveMono.ttf",
    "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Regular.ttf",  // Linux
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    "/System/Library/Fonts/Menlo.ttc",  // macOS
    "C:/Windows/Fonts/consola.ttf",     // Windows
    "/system/fonts/Roboto-Regular.ttf",
};

// For characters the main font lacks: accents it may not have, Chinese, Japanese, Korean.
const char* const kFallbackFiles[] = {
    "/system/fonts/Roboto-Regular.ttf",
    "/system/fonts/NotoSansCJK-Regular.ttc",
    "/system/fonts/DroidSansFallback.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
};

constexpr float kFontSizes[3] = {11.5f, 14.0f, 18.0f};  // Small, Body, Title, in layout units

}  // namespace

Text::~Text() { close(); }

bool Text::open(SDL_Renderer* renderer, float unit) {
    close();
    renderer_ = renderer;
    unit_ = unit;
    engine_ = TTF_CreateRendererTextEngine(renderer);
    if (engine_ == nullptr) SDL_Log("No text engine: %s", SDL_GetError());
    for (const char* path : kFontFiles) {
        if (engine_ == nullptr || ::access(path, R_OK) != 0) continue;
        bool ok = true;
        for (int i = 0; i < 3 && ok; i++) {
            fonts_[i] = TTF_OpenFont(path, std::round(kFontSizes[i] * unit));
            ok = fonts_[i] != nullptr;
        }
        if (ok) {
            fontName_ = path;
            break;
        }
        for (auto& font : fonts_) {
            if (font) TTF_CloseFont(font);
            font = nullptr;
        }
    }
    if (fonts_[0] == nullptr) {
        fontName_ = "SDL debug font";
        return false;
    }
    int added = 0;
    for (const char* path : kFallbackFiles) {
        if (added == 2 || fontName_ == path || ::access(path, R_OK) != 0) continue;
        for (int i = 0; i < 3; i++) {
            if (TTF_Font* fallback = TTF_OpenFont(path, std::round(kFontSizes[i] * unit))) {
                TTF_AddFallbackFont(fonts_[i], fallback);
                fallbacks_.push_back(fallback);
            }
        }
        added++;
    }
    return true;
}

void Text::close() {
    for (auto& [key, cached] : cache_) TTF_DestroyText(cached.text);
    cache_.clear();
    for (auto& font : fonts_) {
        if (font) TTF_CloseFont(font);
        font = nullptr;
    }
    for (TTF_Font* fallback : fallbacks_) TTF_CloseFont(fallback);
    fallbacks_.clear();
    if (engine_) TTF_DestroyRendererTextEngine(engine_);
    engine_ = nullptr;
}

float Text::debugScale(Font which) const {
    return std::max(1.0f, std::round(kFontSizes[static_cast<int>(which)] * unit_ / 8.0f));
}

float Text::height(Font which) const {
    if (TTF_Font* f = font(which)) return static_cast<float>(TTF_GetFontHeight(f));
    return 8.0f * debugScale(which);
}

float Text::width(Font which, std::string_view text) {
    if (text.empty()) return 0;
    if (TTF_Font* f = font(which)) {
        int w = 0, h = 0;
        TTF_GetStringSize(f, text.data(), text.size(), &w, &h);
        return static_cast<float>(w);
    }
    size_t characters = 0;
    for (char c : text) characters += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    return static_cast<float>(characters) * 8.0f * debugScale(which);
}

size_t Text::fitLength(Font which, std::string_view text, float maxWidth) {
    if (maxWidth <= 0 || text.empty()) return 0;
    if (TTF_Font* f = font(which)) {
        int measured = 0;
        size_t length = 0;
        TTF_MeasureString(f, text.data(), text.size(), static_cast<int>(maxWidth), &measured, &length);
        return utf8Start(text, std::min(length, text.size()));
    }
    size_t characters = static_cast<size_t>(maxWidth / (8.0f * debugScale(which))), at = 0;
    for (size_t n = 0; at < text.size() && n < characters; n++) {
        do at++;
        while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80);
    }
    return at;
}

std::string Text::fit(Font which, std::string_view text, float maxWidth, Elide elide) {
    const std::string_view ellipsis = font(which) ? "\u2026" : "...";
    float ellipsisWidth = width(which, ellipsis);
    if (elide == Elide::Middle) {
        size_t tail = text.size();
        for (int characters = 0; tail > 0 && characters < 9; characters++) tail = utf8Start(text, tail - 1);
        float tailWidth = width(which, text.substr(tail));
        if (ellipsisWidth + tailWidth < maxWidth * 0.6f) {
            std::string_view head = text.substr(0, tail);
            head = head.substr(0, fitLength(which, head, maxWidth - ellipsisWidth - tailWidth));
            return std::string(head) + std::string(ellipsis) + std::string(text.substr(tail));
        }
    }
    return std::string(text.substr(0, fitLength(which, text, maxWidth - ellipsisWidth))) + std::string(ellipsis);
}

float Text::draw(Font which, std::string_view text, float x, float y, SDL_Color color, float maxWidth, Elide elide) {
    if (text.empty()) return 0;
    std::string shown(text);
    if (maxWidth > 0 && width(which, text) > maxWidth) shown = fit(which, text, maxWidth, elide);
    x = std::round(x);
    y = std::round(y);
    TTF_Font* f = font(which);
    if (f == nullptr) {
        float scale = debugScale(which);
        SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
        SDL_SetRenderScale(renderer_, scale, scale);
        SDL_RenderDebugText(renderer_, x / scale, y / scale, shown.c_str());
        SDL_SetRenderScale(renderer_, 1, 1);
        return width(which, shown);
    }
    std::string key = std::to_string(static_cast<int>(which)) + '\x1f' + shown;
    auto it = cache_.find(key);
    if (it == cache_.end()) {
        TTF_Text* created = TTF_CreateText(engine_, f, shown.data(), shown.size());
        if (created == nullptr) return 0;
        it = cache_.emplace(std::move(key), Cached{created, frame_}).first;
    }
    it->second.frame = frame_;
    TTF_SetTextColor(it->second.text, color.r, color.g, color.b, color.a);
    TTF_DrawRendererText(it->second.text, x, y);
    int w = 0, h = 0;
    TTF_GetTextSize(it->second.text, &w, &h);
    return static_cast<float>(w);
}

void Text::endFrame() {
    if (cache_.size() > 600) {
        for (auto it = cache_.begin(); it != cache_.end();) {
            if (it->second.frame < frame_) {
                TTF_DestroyText(it->second.text);
                it = cache_.erase(it);
            } else {
                ++it;
            }
        }
    }
    frame_++;
}

// ---------------------------------------------------------------- canvas

void Canvas::begin(SDL_Renderer* renderer, Text& text, float unit) {
    renderer_ = renderer;
    text_ = &text;
    unit_ = unit;
    targets_.clear();
    scrolls_.clear();
}

void Canvas::end() {
    lastTargets_ = std::move(targets_);
    lastScrolls_ = std::move(scrolls_);
    targets_.clear();
    scrolls_.clear();
    text_->endFrame();
}

void Canvas::fill(const Rect& rect, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    SDL_FRect r = rect.sdl();
    SDL_RenderFillRect(renderer_, &r);
}

void Canvas::outline(const Rect& rect, SDL_Color c, float thickness) {
    fill({rect.x, rect.y, rect.w, thickness}, c);
    fill({rect.x, rect.bottom() - thickness, rect.w, thickness}, c);
    fill({rect.x, rect.y, thickness, rect.h}, c);
    fill({rect.right() - thickness, rect.y, thickness, rect.h}, c);
}

void Canvas::hline(float x, float y, float w, SDL_Color c) { fill({x, y, w, std::max(1.0f, std::round(unit_ * 0.5f))}, c); }
void Canvas::vline(float x, float y, float h, SDL_Color c) { fill({x, y, std::max(1.0f, std::round(unit_ * 0.5f)), h}, c); }

float Canvas::label(Font font, std::string_view text, float x, float y, SDL_Color c, float maxWidth, Elide elide) {
    return text_->draw(font, text, x, y, c, maxWidth, elide);
}

float Canvas::paragraph(Font font, std::string_view text, float x, float y, float maxWidth, SDL_Color c, bool draw) {
    float lineHeight = text_->height(font) * 1.15f, top = y;
    size_t at = 0;
    while (at <= text.size()) {
        size_t newline = text.find('\n', at);
        std::string_view line = text.substr(at, newline == std::string_view::npos ? std::string_view::npos : newline - at);
        do {
            size_t fits = std::max<size_t>(text_->fitLength(font, line, maxWidth), 1);
            fits = std::min(fits, line.size());
            if (fits < line.size()) {
                // Break after the last space that fits; a long word (a path) breaks anywhere.
                size_t space = line.substr(0, fits + 1).find_last_of(' ');
                if (space != std::string_view::npos && space > 0) fits = space + 1;
            }
            if (draw) text_->draw(font, line.substr(0, fits), x, y, c);
            y += lineHeight;
            line.remove_prefix(fits);
        } while (!line.empty());
        if (newline == std::string_view::npos) break;
        at = newline + 1;
    }
    return y - top;
}

void Canvas::labelIn(const Rect& rect, Font font, std::string_view text, SDL_Color c, float pad) {
    float h = text_->height(font);
    float room = rect.w - 2 * std::max(pad, u(6));
    float x = pad >= 0 ? rect.x + pad : rect.x + (rect.w - std::min(text_->width(font, text), room)) / 2;
    text_->draw(font, text, x, rect.y + (rect.h - h) / 2, c, room);
}

void Canvas::onTap(const Rect& rect, Action tap, Action longPress) {
    targets_.push_back({rect, std::move(tap), std::move(longPress)});
}

Rect Canvas::button(const Rect& rect, std::string_view text, Action tap, bool highlighted, bool enabled, SDL_Color tint) {
    fill(rect, highlighted ? color::accentDark : color::surface);
    outline(rect, highlighted ? color::accent : color::line, std::max(1.0f, std::round(unit_ * 0.6f)));
    labelIn(rect, Font::Body, text, !enabled ? color::faint : highlighted ? color::accent : tint);
    if (enabled) onTap(rect, std::move(tap));
    return rect;
}

float Canvas::buttonWidth(std::string_view text) {
    return text_->width(Font::Body, text) + u(24);
}

void Canvas::scrollArea(const Rect& rect, float* offset, float max) {
    max = std::max(0.0f, max);
    if (offset != nullptr) *offset = std::clamp(*offset, 0.0f, max);
    scrolls_.push_back({rect, offset, max});
}

void Canvas::modal(const Rect& rect, Action outside) {
    Rect screen{-1e6f, -1e6f, 2e6f, 2e6f};
    onTap(screen, outside ? std::move(outside) : [] {});
    onTap(rect, [] {});
    scrolls_.push_back({screen, nullptr, 0});
}

bool Canvas::tap(float x, float y) const {
    for (auto it = lastTargets_.rbegin(); it != lastTargets_.rend(); ++it) {
        if (!it->rect.contains(x, y)) continue;
        if (it->tap) {
            Action action = it->tap;  // a copy: the action may change what is on screen
            action();
            return true;
        }
    }
    return false;
}

bool Canvas::longPress(float x, float y) const {
    for (auto it = lastTargets_.rbegin(); it != lastTargets_.rend(); ++it) {
        if (!it->rect.contains(x, y)) continue;
        if (!it->longPress) return false;  // the front-most target has no long press
        Action action = it->longPress;
        action();
        return true;
    }
    return false;
}

bool Canvas::scrollAt(float x, float y, float** offset, float* max) const {
    for (auto it = lastScrolls_.rbegin(); it != lastScrolls_.rend(); ++it) {
        if (!it->rect.contains(x, y)) continue;
        if (it->offset == nullptr) return false;
        *offset = it->offset;
        *max = it->max;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- pointer

void Pointer::down(float x, float y, Uint64 now) {
    pressed_ = true;
    dragging_ = longPressed_ = false;
    startX_ = lastX_ = x;
    startY_ = lastY_ = y;
    downAt_ = lastAt_ = now;
    velocityY_ = 0;
}

SDL_FPoint Pointer::move(float x, float y, Uint64 now) {
    if (!pressed_ || longPressed_) return {0, 0};
    if (!dragging_ && std::hypot(x - startX_, y - startY_) > slop_) dragging_ = true;
    if (!dragging_) return {0, 0};
    SDL_FPoint delta{x - lastX_, y - lastY_};
    if (now > lastAt_) {
        float instant = delta.y * 1000.0f / static_cast<float>(now - lastAt_);
        velocityY_ = velocityY_ * 0.6f + instant * 0.4f;
    }
    lastX_ = x;
    lastY_ = y;
    lastAt_ = now;
    return delta;
}

Pointer::Release Pointer::up(float, float, Uint64 now) {
    if (!pressed_) return Release::Nothing;
    pressed_ = false;
    if (longPressed_) return Release::Nothing;
    if (!dragging_) return Release::Tap;
    if (now - lastAt_ > 80) velocityY_ = 0;  // the finger stopped before lifting: no fling
    return Release::Drag;
}

bool Pointer::longPressDue(Uint64 now) {
    if (!pressed_ || dragging_ || longPressed_ || now - downAt_ < kLongPressMs) return false;
    longPressed_ = true;
    return true;
}

}  // namespace inode::ui
