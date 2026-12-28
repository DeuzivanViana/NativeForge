#include "viewers/text_document.h"

#include <algorithm>
#include <cerrno>

#include "base/utf8.h"
#include "files/file.h"

namespace inode::viewers {
namespace {

bool isContinuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

}  // namespace

Status TextDocument::load(const std::string& path) {
    Status status;
    const files::File file = files::File::openRead(path, status);
    if (!file.isOpen()) return status;
    const uint64_t size = file.size();
    std::string bytes(static_cast<size_t>(std::min<uint64_t>(size, kMostBytes)), '\0');
    const long count = file.readAt(0, bytes.data(), bytes.size());
    if (count < 0) return Status::fromErrno("Read " + path, errno);
    bytes.resize(static_cast<size_t>(count));
    setBytes(bytes, size);
    return Status::success();
}

void TextDocument::setBytes(std::string_view bytes, uint64_t fileSize) {
    fileSize_ = fileSize;
    cut_ = fileSize > bytes.size();
    // Do not cut a character in two.
    if (cut_ && !bytes.empty()) bytes = bytes.substr(0, utf8Start(bytes, bytes.size() - 1));
    binary_ = bytes.find('\0') != std::string_view::npos;
    latin1_ = !isValidUtf8(bytes);
    text_.clear();
    text_.reserve(bytes.size());
    for (const char character : bytes) {
        const auto c = static_cast<unsigned char>(character);
        if (c == '\r') continue;
        if (c == '\t') {
            text_ += "    ";
        } else if (c < 0x20 && c != '\n') {
            text_ += '.';
        } else if (latin1_ && c >= 0x80) {
            text_ += static_cast<char>(0xC0 | (c >> 6));
            text_ += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            text_ += character;
        }
    }
    sourceLines_ = static_cast<size_t>(std::count(text_.begin(), text_.end(), '\n')) + 1;
    lines_.clear();
}

void TextDocument::wrap(size_t columns) {
    lines_.clear();
    size_t number = 0;
    for (size_t at = 0; at <= text_.size();) {
        const size_t end = std::min(text_.find('\n', at), text_.size());
        number++;
        size_t start = at;
        do {
            // Up to `columns` characters, not bytes.
            size_t cut = start;
            for (size_t n = 0; cut < end && n < columns; n++) {
                do cut++;
                while (cut < end && isContinuation(text_[cut]));
            }
            lines_.push_back({start, cut - start, start == at ? number : 0});
            start = cut;
        } while (start < end);
        at = end + 1;
    }
}

}  // namespace inode::viewers
