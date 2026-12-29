#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace kortavo::ui {

// What a movie can be exported as, for the export screen and the settings.
inline constexpr std::array<int, 5> kSides{480, 720, 1080, 1440, 2160};
inline constexpr std::array<std::string_view, 5> kSideNames{"480p", "720p", "1080p", "2K", "4K"};
inline constexpr std::array<int, 5> kRates{24, 25, 30, 50, 60};
inline constexpr std::array<std::string_view, 5> kRateNames{"24", "25", "30", "50", "60"};
inline constexpr std::array<std::string_view, 2> kCodecNames{"H.264 (plays anywhere)", "H.265 (smaller)"};  // as media::VideoCodec

template <typename Values, typename Value>
int placeOf(const Values& values, Value value) {
    return static_cast<int>(std::find(values.begin(), values.end(), value) - values.begin());
}

}  // namespace kortavo::ui
