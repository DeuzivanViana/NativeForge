#pragma once

#include <array>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "platform/sdl_handles.h"
#include "ui/canvas.h"

namespace inode::platform {

// Text with a font of the system, monospaced when there is one. Shaped strings are kept between frames, since a list
// shows the same names again and again. Without any font file it uses SDL's built-in 8x8 one.
class TextRenderer {
public:
    TextRenderer(SDL_Renderer* renderer, float unit);
    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;

    float height(ui::Font font) const;
    float width(ui::Font font, std::string_view text) const;
    // How many bytes of `text` fit in `width`, in whole characters.
    size_t fitLength(ui::Font font, std::string_view text, float width) const;
    void draw(ui::Font font, std::string_view text, ui::Point topLeft, ui::Color color);
    // Forgets the strings that were not drawn for a while.
    void endFrame();

private:
    static constexpr size_t kFonts = 3;
    using Family = std::array<FontHandle, kFonts>;  // the same font at every size

    struct Shaped {
        TextHandle text;
        uint64_t frame;
    };

    Family openFamily(const char* path) const;
    void addFallbacks();
    TTF_Font* fontOf(ui::Font font) const { return fonts_[static_cast<size_t>(font)].get(); }
    float debugScale(ui::Font font) const;
    void drawDebug(ui::Font font, const std::string& text, ui::Point at, ui::Color color) const;

    SDL_Renderer* renderer_;
    float unit_;
    uint64_t frame_ = 0;
    // Destroyed from the last to the first: strings, fonts, what they fall back to, the engine.
    TextEngineHandle engine_;
    std::vector<Family> fallbacks_;
    Family fonts_;
    std::unordered_map<std::string, Shaped> shaped_;
};

}  // namespace inode::platform
