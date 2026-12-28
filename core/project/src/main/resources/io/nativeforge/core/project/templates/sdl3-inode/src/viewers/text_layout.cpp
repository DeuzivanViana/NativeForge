#include "viewers/text_layout.h"

#include <algorithm>

namespace inode::viewers {
namespace {

// The end of the UTF-8 character that starts at `at`.
size_t nextCharacter(std::string_view text, size_t at) {
    do at++;
    while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80);
    return at;
}

}  // namespace

void TextLayout::wrap(std::string_view text, size_t columns) {
    lines_.clear();
    size_t number = 0;
    for (size_t at = 0; at <= text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        size_t start = at, used = 0;
        number++;
        for (size_t next = at; next < end;) {
            const size_t width = text[next] == '\t' ? kTabColumns : 1;
            if (used + width > columns && next > start) {
                lines_.push_back({start, next, start == at ? number : 0});
                start = next;
                used = 0;
            }
            used += width;
            next = nextCharacter(text, next);
        }
        lines_.push_back({start, end, start == at ? number : 0});
        at = end + 1;
    }
}

size_t TextLayout::lineOf(size_t position) const {
    const auto after = std::upper_bound(lines_.begin(), lines_.end(), position, [](size_t wanted, const Line& line) { return wanted < line.start; });
    return after == lines_.begin() ? 0 : static_cast<size_t>(after - lines_.begin()) - 1;
}

std::string TextLayout::shown(std::string_view part) {
    std::string out;
    out.reserve(part.size());
    for (const char c : part) {
        if (c == '\t') out.append(kTabColumns, ' ');
        else out += static_cast<unsigned char>(c) < 0x20 ? '.' : c;
    }
    return out;
}

size_t TextLayout::positionAt(std::string_view text, const Line& line, size_t shownBytes) {
    size_t at = line.start;
    for (size_t used = 0; at < line.end;) {
        const size_t next = std::min(nextCharacter(text, at), line.end);
        used += text[at] == '\t' ? kTabColumns : next - at;
        if (used > shownBytes) break;
        at = next;
    }
    return at;
}

}  // namespace inode::viewers
