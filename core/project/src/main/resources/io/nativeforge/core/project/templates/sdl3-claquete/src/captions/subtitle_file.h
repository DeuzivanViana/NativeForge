// SubRip (.srt) and WebVTT (.vtt), which every player and video site reads.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "captions/cue.h"

namespace claquete::captions {

// The cues of either format, by start. Whatever cannot be read is left out; no cue at all means it was no such file.
std::vector<Cue> parse(std::string_view file);

std::string toSubRip(const std::vector<Cue>& cues);
std::string toWebVtt(const std::vector<Cue>& cues);

}  // namespace claquete::captions
