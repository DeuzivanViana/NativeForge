#include "captions/subtitle_file.h"

#include <algorithm>
#include <cstdio>
#include <optional>

#include "base/text.h"

namespace claquete::captions {
namespace {

constexpr Micros kMilli = 1000;
constexpr size_t kMostHourDigits = 4;

// Digits from `at` on; none is an error.
std::optional<Micros> number(std::string_view text, size_t& at, size_t mostDigits) {
    const size_t begin = at;
    Micros value = 0;
    while (at < text.size() && at - begin < mostDigits && text[at] >= '0' && text[at] <= '9') value = value * 10 + (text[at++] - '0');
    if (at == begin) return std::nullopt;
    return value;
}

// "01:02:03,450", "01:02:03.450" or "02:03.450".
std::optional<Micros> parseTime(std::string_view text) {
    text = trimmed(text);
    Micros seconds = 0;
    size_t at = 0;
    for (int part = 0; part < 3; part++) {
        const auto value = number(text, at, kMostHourDigits);
        if (!value) return std::nullopt;
        seconds = seconds * 60 + *value;
        if (at >= text.size() || text[at] != ':') break;
        at++;
    }
    Micros milli = 0;
    if (at < text.size() && (text[at] == ',' || text[at] == '.')) {
        at++;
        const size_t begin = at;
        milli = number(text, at, 3).value_or(0);
        for (size_t digits = at - begin; digits < 3; digits++) milli *= 10;
    }
    return seconds * kSecond + milli * kMilli;
}

// Without <i>, <c.yellow> and the like, and with the few entities WebVTT has.
std::string plainText(std::string_view line) {
    std::string text;
    for (size_t at = 0; at < line.size(); at++) {
        if (line[at] == '<') {
            const size_t end = line.find('>', at);
            if (end != std::string_view::npos) {
                at = end;
                continue;
            }
        }
        text += line[at];
    }
    constexpr std::pair<std::string_view, std::string_view> kEntities[] = {{"&lt;", "<"}, {"&gt;", ">"}, {"&nbsp;", " "}, {"&amp;", "&"}};
    for (const auto& [entity, character] : kEntities) {
        for (size_t at = 0; (at = text.find(entity, at)) != std::string::npos; at += character.size()) text.replace(at, entity.size(), character);
    }
    return text;
}

std::string timeText(Micros time, char point) {
    const auto milli = static_cast<long long>(std::max<Micros>(time, 0) / kMilli);
    char text[40];
    std::snprintf(text, sizeof text, "%02lld:%02lld:%02lld%c%03lld", milli / 3'600'000, milli / 60'000 % 60, milli / 1000 % 60, point, milli % 1000);
    return text;
}

std::string timesText(const Cue& cue, char point) { return timeText(cue.start, point) + " --> " + timeText(cue.end, point) + '\n'; }

}  // namespace

std::vector<Cue> parse(std::string_view file) {
    std::vector<Cue> cues;
    Cue* open = nullptr;
    for (const std::string& line : linesOf(validUtf8(file))) {
        if (const size_t arrow = line.find("-->"); arrow != std::string::npos) {
            // After the end time WebVTT may say where on the screen the cue goes.
            const std::string_view after = trimmed(std::string_view(line).substr(arrow + 3));
            const auto start = parseTime(std::string_view(line).substr(0, arrow)), end = parseTime(after.substr(0, after.find(' ')));
            open = nullptr;
            if (!start || !end || *end <= *start) continue;
            open = &cues.emplace_back(Cue{*start, *end, {}, {}});
        } else if (trimmed(line).empty()) {
            open = nullptr;
        } else if (open != nullptr) {
            if (!open->text.empty()) open->text += '\n';
            open->text += plainText(line);
        }
    }
    std::erase_if(cues, [](const Cue& cue) { return trimmed(cue.text).empty(); });
    std::stable_sort(cues.begin(), cues.end(), [](const Cue& a, const Cue& b) { return a.start < b.start; });
    return cues;
}

std::string toSubRip(const std::vector<Cue>& cues) {
    std::string file;
    int number = 1;
    for (const Cue& cue : cues) file += std::to_string(number++) + '\n' + timesText(cue, ',') + cue.text + "\n\n";
    return file;
}

std::string toWebVtt(const std::vector<Cue>& cues) {
    std::string file = "WEBVTT\n\n";
    for (const Cue& cue : cues) file += timesText(cue, '.') + cue.text + "\n\n";
    return file;
}

}  // namespace claquete::captions
