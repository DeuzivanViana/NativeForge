#include "ui/words.h"

#include <array>
#include <cstdio>
#include <ctime>

namespace vigil::ui {
namespace {

std::string formatTime(int64_t seconds, const char* format) {
    const auto time = static_cast<std::time_t>(seconds);
    std::tm local{};
    ::localtime_r(&time, &local);
    std::array<char, 48> text{};
    std::strftime(text.data(), text.size(), format, &local);
    return text.data();
}

}  // namespace

const char* nameOf(vision::Kind kind) {
    switch (kind) {
        case vision::Kind::Person: return "Person";
        case vision::Kind::Motion: return "Movement";
        case vision::Kind::Light: return "Change of light";
        case vision::Kind::Tamper: return "Camera covered or turned";
        case vision::Kind::None: break;
    }
    return "Quiet";
}

std::string clockTime(int64_t seconds) { return formatTime(seconds, "%H:%M:%S"); }
std::string dayAndTime(int64_t seconds) { return formatTime(seconds, "%e %b, %H:%M:%S"); }

std::string duration(int64_t seconds) {
    if (seconds < 60) return std::to_string(seconds) + " s";
    if (seconds < 3600) return std::to_string(seconds / 60) + " min " + std::to_string(seconds % 60) + " s";
    return std::to_string(seconds / 3600) + " h " + std::to_string(seconds % 3600 / 60) + " min";
}

std::string sizeText(uint64_t bytes) {
    constexpr const char* kUnits[] = {"KB", "MB", "GB"};
    double value = static_cast<double>(bytes) / 1024;
    size_t unit = 0;
    for (; value >= 1024 && unit < 2; unit++) value /= 1024;
    std::array<char, 24> text{};
    std::snprintf(text.data(), text.size(), value < 10 ? "%.1f %s" : "%.0f %s", value, kUnits[unit]);
    return text.data();
}

}  // namespace vigil::ui
