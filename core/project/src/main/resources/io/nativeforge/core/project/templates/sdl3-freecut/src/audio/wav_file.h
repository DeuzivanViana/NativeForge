#pragma once

#include <cstdint>
#include <string>

namespace freecut::audio {

// What a WAV file of 16-bit samples begins with. `bytes`: of all its samples.
std::string wavHeader(int channels, int rate, uint32_t bytes);

}  // namespace freecut::audio
