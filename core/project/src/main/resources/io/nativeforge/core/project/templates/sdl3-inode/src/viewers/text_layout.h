#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace inode::viewers {

// Where the lines of an edited text break on a screen some columns wide. A tab takes kTabColumns, any other character one.
class TextLayout {
public:
    static constexpr size_t kTabColumns = 4;

    struct Line {
        size_t start, end;  // bytes of the text, without the line break
        size_t number;      // of the line in the file, or 0 for the rest of a line that was wrapped
    };

    void wrap(std::string_view text, size_t columns);

    const std::vector<Line>& lines() const { return lines_; }
    // The index of the line that shows a position. Where a line was wrapped, that is the second half.
    size_t lineOf(size_t position) const;

    // A part of the text as it is drawn: tabs as spaces, and other control characters as dots.
    static std::string shown(std::string_view part);
    // The position in `line` reached by the first `shownBytes` bytes of what shown() makes of it.
    static size_t positionAt(std::string_view text, const Line& line, size_t shownBytes);

private:
    std::vector<Line> lines_;
};

}  // namespace inode::viewers
