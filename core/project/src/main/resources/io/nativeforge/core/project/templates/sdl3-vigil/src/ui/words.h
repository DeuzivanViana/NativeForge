// Words for what the program knows.
#pragma once

#include <cstdint>
#include <string>

#include "vision/detection.h"

namespace vigil::ui {

const char* nameOf(vision::Kind kind);
std::string clockTime(int64_t seconds);     // 14:03:27
std::string dayAndTime(int64_t seconds);    // 28 Dec, 14:03
std::string duration(int64_t seconds);      // 4 min 12 s
std::string sizeText(uint64_t bytes);       // 12.4 MB

}  // namespace vigil::ui
