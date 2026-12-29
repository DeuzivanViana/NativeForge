#pragma once

#include <algorithm>
#include <cstdint>

namespace claquete {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;

    static constexpr Color fromHex(uint32_t rgb) {
        return {static_cast<uint8_t>(rgb >> 16), static_cast<uint8_t>(rgb >> 8), static_cast<uint8_t>(rgb)};
    }
    constexpr Color withAlpha(float alpha) const { return {r, g, b, static_cast<uint8_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f)}; }
    constexpr uint32_t packed() const { return uint32_t{r} << 24 | uint32_t{g} << 16 | uint32_t{b} << 8 | a; }
    static constexpr Color fromPacked(uint32_t rgba) {
        return {static_cast<uint8_t>(rgba >> 24), static_cast<uint8_t>(rgba >> 16), static_cast<uint8_t>(rgba >> 8), static_cast<uint8_t>(rgba)};
    }
    bool operator==(const Color&) const = default;
};

}  // namespace claquete
