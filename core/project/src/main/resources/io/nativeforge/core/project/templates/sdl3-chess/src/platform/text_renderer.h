#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

#include "platform/sdl_handles.h"
#include "ui/canvas.h"

namespace nightfile::platform {

/// Draws text with a font of the system. Laying text out is slow, so what was drawn lately is kept.
class TextRenderer {
public:
    TextRenderer(SDL_Renderer* renderer, float unit);

    float width(std::string_view text, ui::TextStyle style) const;
    void draw(std::string_view text, const ui::Rect& rect, ui::TextStyle style, ui::Rgba color, ui::Align align);
    /// Forgets texts that are no longer drawn. Call it once a frame.
    void endFrame();

private:
    static constexpr int kStyleCount = 5;

    struct CachedText {
        TextHandle text;
        std::uint64_t lastFrame = 0;
    };

    TTF_Font* font(ui::TextStyle style) const { return fonts_[static_cast<std::size_t>(style)].get(); }
    std::string fitted(std::string_view text, ui::TextStyle style, float maxWidth) const;
    TTF_Text* layOut(const std::string& text, ui::TextStyle style);

    std::array<FontHandle, kStyleCount> fonts_;
    TextEngineHandle engine_;                             // freed after the texts and before the fonts
    std::unordered_map<std::string, CachedText> cache_;
    std::uint64_t frame_ = 0;
};

}  // namespace nightfile::platform
