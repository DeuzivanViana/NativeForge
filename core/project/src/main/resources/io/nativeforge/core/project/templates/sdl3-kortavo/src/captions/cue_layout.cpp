#include "captions/cue_layout.h"

#include <string_view>

#include "base/text.h"
#include "captions/languages.h"

namespace kortavo::captions {
namespace {

using timeline::TimedWord;

bool endsSentence(std::string_view word) {
    while (!word.empty() && (word.back() == '"' || word.back() == '\'' || word.back() == ')')) word.remove_suffix(1);
    if (word.ends_with("。") || word.ends_with("？") || word.ends_with("！")) return true;
    return !word.empty() && std::string_view(".!?").find(word.back()) != std::string_view::npos;
}

bool startsNewCue(const Cue& cue, const TimedWord& next, const CueLimits& limits) {
    const TimedWord& last = cue.words.back();
    return endsSentence(last.text) || next.start - (cue.start + last.end) >= limits.pause || next.end - cue.start > limits.longest ||
           cue.words.size() >= limits.words || characterCount(cue.text) + (limits.spaces ? 1 : 0) + characterCount(next.text) > limits.characters;
}

}  // namespace

CueLimits limitsFor(std::string_view language) {
    if (writesSpaces(language)) return {};
    return {.characters = 16, .words = 16, .spaces = false};
}

std::vector<Cue> layOut(const std::vector<TimedWord>& words, const CueLimits& limits) {
    std::vector<Cue> cues;
    for (const TimedWord& word : words) {
        if (cues.empty() || startsNewCue(cues.back(), word, limits)) cues.push_back({word.start, word.end, {}, {}});
        Cue& cue = cues.back();
        if (!cue.text.empty() && limits.spaces) cue.text += ' ';
        cue.text += word.text;
        cue.end = word.end;
        cue.words.push_back({word.text, word.start - cue.start, word.end - cue.start});
    }
    // What is on the screen as one word cannot light up in parts.
    if (!limits.spaces) {
        for (Cue& cue : cues) cue.words.clear();
    }
    return cues;
}

std::vector<Cue> reflow(const std::vector<Cue>& cues, const CueLimits& limits) {
    std::vector<Cue> all;
    for (const Cue& cue : cues) {
        std::vector<TimedWord> words = cue.words.empty() ? spreadWords(cue.text, cue.end - cue.start) : cue.words;
        for (TimedWord& word : words) {
            word.start += cue.start;
            word.end += cue.start;
        }
        // Cue by cue: what the author kept apart stays apart.
        for (Cue& part : layOut(words, limits)) all.push_back(std::move(part));
    }
    return all;
}

std::vector<TimedWord> spreadWords(std::string_view text, Micros duration) {
    std::vector<TimedWord> words;
    size_t total = 0;
    for (std::string& word : wordsOf(text)) {
        total += characterCount(word) + 1;
        words.push_back({std::move(word), 0, 0});
    }
    size_t before = 0;
    for (TimedWord& word : words) {
        word.start = duration * static_cast<Micros>(before) / static_cast<Micros>(total);
        before += characterCount(word.text) + 1;
        word.end = duration * static_cast<Micros>(before) / static_cast<Micros>(total);
    }
    return words;
}

}  // namespace kortavo::captions
