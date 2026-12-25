#pragma once

#include <cstdint>

/// Every color of the program, so the look can change in one place.
namespace nightfile::ui {

struct Rgba {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 255;

    constexpr Rgba withAlpha(std::uint8_t newAlpha) const { return {red, green, blue, newAlpha}; }
};

constexpr Rgba rgb(std::uint32_t hex) {
    return {static_cast<std::uint8_t>(hex >> 16), static_cast<std::uint8_t>(hex >> 8), static_cast<std::uint8_t>(hex)};
}

namespace theme {

inline constexpr Rgba kBackground = rgb(0x121419);
inline constexpr Rgba kSurface = rgb(0x1C1F27);
inline constexpr Rgba kSurfaceRaised = rgb(0x282C37);
inline constexpr Rgba kText = rgb(0xECEEF3);
inline constexpr Rgba kTextMuted = rgb(0x8C93A3);
inline constexpr Rgba kTextDisabled = rgb(0x4A5060);
inline constexpr Rgba kAccent = rgb(0xF0B469);
inline constexpr Rgba kOnAccent = rgb(0x2A1D0B);
inline constexpr Rgba kDanger = rgb(0xE5636A);
inline constexpr Rgba kScrim = rgb(0x08090C).withAlpha(170);

inline constexpr Rgba kLightSquare = rgb(0xB9C3D3);
inline constexpr Rgba kDarkSquare = rgb(0x5F6F8A);
inline constexpr Rgba kLastMove = kAccent.withAlpha(110);
inline constexpr Rgba kSelected = kAccent.withAlpha(165);
inline constexpr Rgba kCheck = kDanger.withAlpha(190);
inline constexpr Rgba kPremove = rgb(0xC2556B).withAlpha(170);
inline constexpr Rgba kHint = rgb(0x58C4B0).withAlpha(170);
inline constexpr Rgba kLegalTarget = rgb(0x10131A).withAlpha(70);

inline constexpr Rgba kLightClock = rgb(0xE4E7ED);
inline constexpr Rgba kOnLightClock = rgb(0x1A1D24);

}  // namespace theme
}  // namespace nightfile::ui
