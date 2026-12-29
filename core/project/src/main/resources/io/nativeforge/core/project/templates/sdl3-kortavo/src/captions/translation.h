#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "captions/cue.h"

namespace kortavo::captions {

// Captions as numbered lines that any translator or chat can work on: "3| How are you". The first line says what to do.
std::string toLines(const std::vector<Cue>& cues, std::string_view language);
// The answer, at the times of `cues`. Lines are found by their number, so those that got lost, and whatever was written
// around them, do no harm. Empty when there is none.
std::vector<Cue> fromLines(std::string_view answer, const std::vector<Cue>& cues);

}  // namespace kortavo::captions
