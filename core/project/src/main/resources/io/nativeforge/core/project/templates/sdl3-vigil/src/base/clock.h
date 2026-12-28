#pragma once

#include <chrono>
#include <cstdint>

namespace vigil {

// Milliseconds that never jump, for durations.
inline int64_t steadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Seconds since 1970, for dates.
inline int64_t wallSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

}  // namespace vigil
