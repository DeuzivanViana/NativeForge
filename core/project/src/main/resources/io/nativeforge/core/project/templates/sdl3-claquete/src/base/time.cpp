#include "base/time.h"

#include <algorithm>
#include <cstdio>

namespace claquete {

std::string clockText(Micros time) {
    const auto seconds = static_cast<long long>(std::max<Micros>(time, 0) / kSecond);
    char text[40];
    if (seconds >= 3600) std::snprintf(text, sizeof text, "%lld:%02lld:%02lld", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else std::snprintf(text, sizeof text, "%lld:%02lld", seconds / 60, seconds % 60);
    return text;
}

std::string preciseClockText(Micros time) {
    const auto tenth = static_cast<int>(std::max<Micros>(time, 0) % kSecond / (kSecond / 10));
    return clockText(time) + '.' + static_cast<char>('0' + tenth);
}

}  // namespace claquete
