#pragma once

#include "captions/cue.h"

namespace kortavo::captions {

// How much text is on the screen at once.
struct CueLimits {
    size_t characters = 32;
    size_t words = 7;
    Micros longest = 4 * kSecond;
    Micros pause = kSecond * 6 / 10;  // a silence this long begins a new cue
    bool spaces = true;               // between words
};
// Languages that write without spaces, such as Japanese, have wider letters and other limits.
CueLimits limitsFor(std::string_view language);

// Turns what was said, word by word, into cues that can be read: a new one at pauses, ends of sentences and limits.
// The times of `words` are those of the project.
std::vector<Cue> layOut(const std::vector<timeline::TimedWord>& words, const CueLimits& limits);
// Long cues cut into readable ones. Words without times get a share of the time by their length.
std::vector<Cue> reflow(const std::vector<Cue>& cues, const CueLimits& limits);

// Words with times for a text that has none.
std::vector<timeline::TimedWord> spreadWords(std::string_view text, Micros duration);

}  // namespace kortavo::captions
