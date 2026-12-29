#pragma once

#include <array>
#include <string_view>

namespace freecut::ui {

// The shapes of a movie, by the places they are made for.
struct Format {
    int width, height;
    std::string_view ratio, places;
};
inline constexpr std::array<Format, 8> kFormats{{{9, 16, "9:16", "TikTok, Reels"},
                                                 {16, 9, "16:9", "YouTube, TV"},
                                                 {1, 1, "1:1", "Square post"},
                                                 {4, 5, "4:5", "Instagram"},
                                                 {3, 4, "3:4", "Portrait"},
                                                 {4, 3, "4:3", "Classic"},
                                                 {2, 1, "2:1", "Wide"},
                                                 {21, 9, "21:9", "Cinema"}}};

}  // namespace freecut::ui
