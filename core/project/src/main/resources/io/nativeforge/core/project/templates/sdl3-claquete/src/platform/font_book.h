#pragma once

#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "platform/sdl_handles.h"

namespace claquete::platform {

// The fonts of the system by the ids of render::fonts(), at any size, with others behind them for characters they lack.
// Each thread has a book of its own.
class FontBook {
public:
    struct Face {
        std::string id = "sans";
        bool bold = false, italic = false;
        int pixels = 16, outline = 0;

        auto operator<=>(const Face&) const = default;
    };

    FontBook() = default;
    ~FontBook();
    FontBook(const FontBook&) = delete;
    FontBook& operator=(const FontBook&) = delete;

    // Null when the system has no font at all.
    TTF_Font* font(const Face& face);
    // In pixels, of one line.
    int width(const Face& face, std::string_view text);
    int height(const Face& face);
    // How many bytes of the text fit in `width`.
    size_t fit(const Face& face, std::string_view text, int width);
    // Text of one line; null when it cannot be drawn.
    SurfaceHandle render(const Face& face, std::string_view text, SDL_Color color);

private:
    struct Opened {
        std::vector<FontHandle> fallbacks;
        FontHandle font;  // goes first
    };
    std::map<Face, Opened> fonts_;
};

}  // namespace claquete::platform
