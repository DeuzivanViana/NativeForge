#include "captions/translation.h"

#include <algorithm>
#include <cctype>

#include "base/text.h"

namespace kortavo::captions {

std::string toLines(const std::vector<Cue>& cues, std::string_view language) {
    std::string lines = "Translate these captions into " + std::string(language) + ". Keep the number at the beginning of each line.\n\n";
    for (size_t i = 0; i < cues.size(); i++) {
        std::string text = cues[i].text;
        std::replace(text.begin(), text.end(), '\n', ' ');
        lines += std::to_string(i + 1) + "| " + text + "\n";
    }
    return lines;
}

std::vector<Cue> fromLines(std::string_view answer, const std::vector<Cue>& cues) {
    std::vector<Cue> translated(cues.size());
    for (const std::string& whole : linesOf(answer)) {
        const std::string_view line = trimmed(whole);
        size_t digits = 0, number = 0;
        for (; digits < line.size() && digits < 7 && std::isdigit(static_cast<unsigned char>(line[digits])) != 0; digits++) number = number * 10 + static_cast<size_t>(line[digits] - '0');
        if (digits == 0 || number == 0 || number > cues.size()) continue;
        std::string_view rest = trimmed(line.substr(digits));
        // Translators like to change the sign: a wide one, a point, a bracket.
        constexpr std::string_view kWide = "｜";
        if (rest.starts_with(kWide)) rest.remove_prefix(kWide.size());
        else if (!rest.empty() && std::string_view("|.):-").find(rest.front()) != std::string_view::npos) rest.remove_prefix(1);
        else continue;
        const Cue& cue = cues[number - 1];
        translated[number - 1] = {cue.start, cue.end, std::string(trimmed(rest)), {}};
    }
    std::erase_if(translated, [](const Cue& cue) { return cue.text.empty(); });
    return translated;
}

}  // namespace kortavo::captions
