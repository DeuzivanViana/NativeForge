#pragma once

#include <cstdint>
#include <string>

namespace claquete {

// Every time and duration of the program, in microseconds: exact at any frame rate that matters, and what Android's
// codecs use.
using Micros = int64_t;

constexpr Micros kSecond = 1'000'000;

constexpr double toSeconds(Micros time) { return static_cast<double>(time) / static_cast<double>(kSecond); }
constexpr Micros fromSeconds(double seconds) { return static_cast<Micros>(seconds * static_cast<double>(kSecond) + (seconds < 0 ? -0.5 : 0.5)); }

// "1:05", or "1:02:05" from an hour on.
std::string clockText(Micros time);
// "1:05.3", for where a tenth matters.
std::string preciseClockText(Micros time);

}  // namespace claquete
