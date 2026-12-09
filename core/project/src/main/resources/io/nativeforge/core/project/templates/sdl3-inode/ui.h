// Drawing: the theme, text with SDL3_ttf, simple shapes, and an immediate-mode list of tap
// targets. Every frame draws the whole screen and registers what can be tapped; the next tap
// is matched against what was drawn last.
#pragma once

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace inode::ui {

// Monochrome black with a single accent: amber, the colour of old monochrome terminals.
namespace color {
constexpr SDL_Color background{0, 0, 0, 255};
constexpr SDL_Color surface{10, 10, 10, 255};     // bars
constexpr SDL_Color raised{20, 20, 20, 255};      // dialogs, pressed rows
constexpr SDL_Color line{36, 36, 36, 255};        // dividers and outlines
constexpr SDL_Color faint{70, 70, 70, 255};
constexpr SDL_Color muted{112, 112, 112, 255};    // details
constexpr SDL_Color text{226, 226, 226, 255};
constexpr SDL_Color bright{255, 255, 255, 255};
constexpr SDL_Color accent{255, 176, 0, 255};     // #FFB000
constexpr SDL_Color accentDark{56, 38, 0, 255};   // selected rows
constexpr SDL_Color danger{255, 82, 82, 255};     // only on Delete
}  // namespace color

SDL_Color withAlpha(SDL_Color color, float alpha);

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;

    float right() const { return x + w; }
    float bottom() const { return y + h; }
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    Rect inset(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
    SDL_FRect sdl() const { return {x, y, w, h}; }
};

enum class Font { Small, Body, Title };
enum class Elide { End, Middle };  // Middle keeps the end of a name: its extension

// Text with a TrueType font from the system (monospaced when there is one), drawn through
// SDL3_ttf's renderer text engine. Shaped strings are cached between frames, since a file
// list redraws the same names again and again. Without any font file it falls back to SDL's
// built-in 8x8 debug font.
class Text {
public:
    ~Text();
    bool open(SDL_Renderer* renderer, float unit);  // (re)opens the fonts for this size
    void close();

    float height(Font font) const;
    float width(Font font, std::string_view text);
    // Draws with the top-left at (x, y). With maxWidth > 0 the text is shortened with "…" to
    // fit. Returns the width drawn.
    float draw(Font font, std::string_view text, float x, float y, SDL_Color color, float maxWidth = 0,
               Elide elide = Elide::End);
    // How many bytes of `text` fit in `maxWidth` (whole characters).
    size_t fitLength(Font font, std::string_view text, float maxWidth);
    // Forgets strings that were not drawn for a while.
    void endFrame();
    const std::string& fontName() const { return fontName_; }

private:
    struct Cached {
        TTF_Text* text;
        uint64_t frame;
    };
    std::string fit(Font font, std::string_view text, float maxWidth, Elide elide);
    TTF_Font* font(Font which) const { return fonts_[static_cast<int>(which)]; }
    float debugScale(Font which) const;

    SDL_Renderer* renderer_ = nullptr;
    TTF_TextEngine* engine_ = nullptr;
    TTF_Font* fonts_[3] = {};
    std::vector<TTF_Font*> fallbacks_;
    std::unordered_map<std::string, Cached> cache_;
    uint64_t frame_ = 0;
    float unit_ = 1;
    std::string fontName_;
};

// One frame's drawing context and tap targets.
class Canvas {
public:
    using Action = std::function<void()>;

    void begin(SDL_Renderer* renderer, Text& text, float unit);
    void end();

    SDL_Renderer* renderer() const { return renderer_; }
    Text& text() { return *text_; }
    float unit() const { return unit_; }
    float u(float units) const { return units * unit_; }

    void fill(const Rect& rect, SDL_Color color);
    void outline(const Rect& rect, SDL_Color color, float thickness = 1);
    void hline(float x, float y, float w, SDL_Color color);
    void vline(float x, float y, float h, SDL_Color color);
    float label(Font font, std::string_view text, float x, float y, SDL_Color color, float maxWidth = 0,
                Elide elide = Elide::End);
    // Text wrapped to `maxWidth` at spaces (or anywhere in long words such as paths). Returns
    // the height used; with draw false it only measures.
    float paragraph(Font font, std::string_view text, float x, float y, float maxWidth, SDL_Color color, bool draw = true);
    // Text centred vertically in `rect`, starting `pad` from its left (or centred when pad < 0).
    void labelIn(const Rect& rect, Font font, std::string_view text, SDL_Color color, float pad = -1);

    // A tap target, matched front to back (the last one added wins).
    void onTap(const Rect& rect, Action tap, Action longPress = nullptr);
    // A flat button: outline, label, optional highlight. Returns its rectangle.
    Rect button(const Rect& rect, std::string_view label, Action tap, bool highlighted = false, bool enabled = true,
                SDL_Color tint = color::text);
    float buttonWidth(std::string_view label);

    // Areas that scroll with a drag: the offset is changed in place, kept within 0..max.
    void scrollArea(const Rect& rect, float* offset, float max);

    // Taps and long presses on what was drawn last frame. False when nothing was hit.
    bool tap(float x, float y) const;
    bool longPress(float x, float y) const;
    // The scroll area under a point, for a drag that starts there.
    bool scrollAt(float x, float y, float** offset, float* max) const;

    // Blocks taps outside `rect` (a dialog over the rest of the screen).
    void modal(const Rect& rect, Action outside);

private:
    struct Target {
        Rect rect;
        Action tap, longPress;
    };
    struct Scroll {
        Rect rect;
        float* offset;
        float max;
    };
    SDL_Renderer* renderer_ = nullptr;
    Text* text_ = nullptr;
    float unit_ = 1;
    std::vector<Target> targets_, lastTargets_;
    std::vector<Scroll> scrolls_, lastScrolls_;
};

// Touch and mouse turned into taps, long presses, drags and flings.
class Pointer {
public:
    static constexpr Uint64 kLongPressMs = 450;

    void down(float x, float y, Uint64 now);
    // Returns the movement since the last call when the pointer is dragging, else 0.
    SDL_FPoint move(float x, float y, Uint64 now);
    enum class Release { Tap, Drag, Nothing };
    Release up(float x, float y, Uint64 now);
    // True once, when the pointer has been held still long enough.
    bool longPressDue(Uint64 now);
    void cancel() { pressed_ = false; }

    bool pressed() const { return pressed_; }
    bool dragging() const { return dragging_; }
    SDL_FPoint start() const { return {startX_, startY_}; }
    float velocityY() const { return velocityY_; }  // pixels per second at release
    void setSlop(float pixels) { slop_ = pixels; }

private:
    bool pressed_ = false, dragging_ = false, longPressed_ = false;
    float startX_ = 0, startY_ = 0, lastX_ = 0, lastY_ = 0, slop_ = 12, velocityY_ = 0;
    Uint64 downAt_ = 0, lastAt_ = 0;
};

}  // namespace inode::ui
