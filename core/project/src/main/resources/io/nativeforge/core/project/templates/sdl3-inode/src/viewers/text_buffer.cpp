#include "viewers/text_buffer.h"

#include <algorithm>
#include <cerrno>

#include "base/format.h"
#include "base/utf8.h"
#include "files/file.h"
#include "files/operations.h"

namespace inode::viewers {
namespace {

// Every line ends in \r\n. A file that mixes both keeps its \r as characters, so nothing is lost.
bool hasWindowsLines(std::string_view bytes) {
    size_t lines = 0;
    for (size_t at = 0; (at = bytes.find('\n', at)) != std::string_view::npos; at++) {
        if (at == 0 || bytes[at - 1] != '\r') return false;
        lines++;
    }
    return lines > 0 && static_cast<size_t>(std::count(bytes.begin(), bytes.end(), '\r')) == lines;
}

}  // namespace

// ---------------------------------------------------------------- the file

Status TextBuffer::load(const std::string& path) {
    Status status;
    const files::File file = files::File::openRead(path, status);
    if (!file.isOpen()) return status;
    if (file.size() > kMostBytes) return Status::failure("Only files up to " + formatSize(kMostBytes) + " can be edited");
    std::string bytes(static_cast<size_t>(file.size()), '\0');
    const long count = file.readAt(0, bytes.data(), bytes.size());
    if (count < 0) return Status::fromErrno("Read " + path, errno);
    bytes.resize(static_cast<size_t>(count));
    return setBytes(std::move(bytes));
}

Status TextBuffer::setBytes(std::string bytes) {
    if (bytes.find('\0') != std::string::npos) return Status::failure("This is not a text file");
    if (!isValidUtf8(bytes)) return Status::failure("Only UTF-8 text can be edited");
    windowsLines_ = hasWindowsLines(bytes);
    if (windowsLines_) std::erase(bytes, '\r');
    text_ = std::move(bytes);
    cursor_ = savedAt_ = 0;
    undo_.clear();
    redo_.clear();
    typing_ = false;
    revision_++;
    return Status::success();
}

std::string TextBuffer::bytes() const {
    if (!windowsLines_) return text_;
    std::string out;
    out.reserve(text_.size() + text_.size() / 16);
    for (const char c : text_) {
        if (c == '\n') out += '\r';
        out += c;
    }
    return out;
}

Status TextBuffer::save(const std::string& path) {
    const Status status = files::saveFile(path, bytes());
    if (status.ok()) {
        savedAt_ = undo_.size();
        typing_ = false;  // what is typed next is a change of its own
    }
    return status;
}

// ---------------------------------------------------------------- moving

size_t TextBuffer::before(size_t position) const { return position == 0 ? 0 : utf8Start(text_, position - 1); }

size_t TextBuffer::after(size_t position) const {
    if (position >= text_.size()) return text_.size();
    do position++;
    while (position < text_.size() && utf8Start(text_, position) != position);
    return position;
}

void TextBuffer::moveTo(size_t position) {
    cursor_ = position >= text_.size() ? text_.size() : utf8Start(text_, position);
    typing_ = false;
}

void TextBuffer::moveLeft() { moveTo(before(cursor_)); }
void TextBuffer::moveRight() { moveTo(after(cursor_)); }

// ---------------------------------------------------------------- changing

void TextBuffer::insert(std::string_view typed) {
    if (typed.empty() || !isValidUtf8(typed)) return;
    apply({cursor_, "", std::string(typed)});
}

void TextBuffer::insertLineBreak() {
    const size_t start = cursor_ == 0 ? 0 : text_.rfind('\n', cursor_ - 1) + 1;  // npos + 1 is 0: the first line
    const size_t end = std::min(text_.find_first_not_of(" \t", start), cursor_);
    insert("\n" + text_.substr(start, end - start));
}

void TextBuffer::eraseBefore() {
    const size_t start = before(cursor_);
    if (start != cursor_) apply({start, text_.substr(start, cursor_ - start), ""});
}

void TextBuffer::eraseAfter() {
    const size_t end = after(cursor_);
    if (end != cursor_) apply({cursor_, text_.substr(cursor_, end - cursor_), ""});
}

bool TextBuffer::joinsLast(const Edit& edit) const {
    if (!typing_ || undo_.empty() || undo_.size() == savedAt_ || edit.added == "\n") return false;
    const Edit& last = undo_.back();
    return edit.removed.empty() && last.removed.empty() && last.at + last.added.size() == edit.at;
}

void TextBuffer::apply(Edit edit) {
    replace(edit.at, edit.removed.size(), edit.added);
    cursor_ = edit.at + edit.added.size();
    redo_.clear();
    if (savedAt_ != kNever && savedAt_ > undo_.size()) savedAt_ = kNever;  // the saved state was undone, and now it is lost
    if (joinsLast(edit)) undo_.back().added += edit.added;
    else undo_.push_back(edit);
    typing_ = edit.removed.empty();
}

void TextBuffer::replace(size_t at, size_t length, const std::string& with) {
    text_.replace(at, length, with);
    revision_++;
}

void TextBuffer::undo() {
    if (undo_.empty()) return;
    Edit edit = std::move(undo_.back());
    undo_.pop_back();
    replace(edit.at, edit.added.size(), edit.removed);
    cursor_ = edit.at + edit.removed.size();
    redo_.push_back(std::move(edit));
    typing_ = false;
}

void TextBuffer::redo() {
    if (redo_.empty()) return;
    Edit edit = std::move(redo_.back());
    redo_.pop_back();
    replace(edit.at, edit.removed.size(), edit.added);
    cursor_ = edit.at + edit.added.size();
    undo_.push_back(std::move(edit));
    typing_ = false;
}

}  // namespace inode::viewers
