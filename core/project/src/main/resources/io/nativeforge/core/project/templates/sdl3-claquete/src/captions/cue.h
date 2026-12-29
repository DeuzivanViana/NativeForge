#pragma once

#include <string>
#include <vector>

#include "timeline/clip.h"

namespace claquete::captions {

// The text of a cue that somebody still has to write.
inline constexpr char kToBeWritten[] = "...";

// A piece of speech with its text: what subtitle files hold and what a speech recognizer finds.
struct Cue {
    Micros start = 0, end = 0;
    std::string text;
    std::vector<timeline::TimedWord> words;  // from the start of the cue; may be empty

    bool operator==(const Cue&) const = default;
};

}  // namespace claquete::captions
