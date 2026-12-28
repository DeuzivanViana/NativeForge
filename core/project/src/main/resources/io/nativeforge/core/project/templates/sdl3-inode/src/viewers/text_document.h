#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "base/status.h"

namespace inode::viewers {

// The text of a file, made safe to show, and split in lines that fit a number of columns.
class TextDocument {
public:
    static constexpr size_t kMostBytes = 4u << 20;

    struct Line {
        size_t start, length;  // in bytes of text()
        size_t number;         // of the line in the file, or 0 for the rest of a line that was wrapped
    };

    Status load(const std::string& path);
    // Takes the bytes of a file: tabs become spaces, other control characters dots, and what is not UTF-8 is read
    // as Latin-1, where every byte is a character.
    void setBytes(std::string_view bytes, uint64_t fileSize);
    void wrap(size_t columns);

    std::string_view text(const Line& line) const { return std::string_view(text_).substr(line.start, line.length); }
    const std::vector<Line>& lines() const { return lines_; }
    size_t sourceLines() const { return sourceLines_; }
    uint64_t fileSize() const { return fileSize_; }
    bool isLatin1() const { return latin1_; }
    bool isBinary() const { return binary_; }
    bool isCut() const { return cut_; }  // only the first kMostBytes are shown

private:
    std::string text_;
    std::vector<Line> lines_;
    size_t sourceLines_ = 0;
    uint64_t fileSize_ = 0;
    bool latin1_ = false, binary_ = false, cut_ = false;
};

}  // namespace inode::viewers
