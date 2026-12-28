#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "base/status.h"

namespace inode::viewers {

// The text of a file being edited: a cursor, what can be undone, and the way back to the file. It knows no screen.
// Positions are bytes, always at the start of a UTF-8 character.
class TextBuffer {
public:
    static constexpr size_t kMostBytes = 1u << 20;

    // Fails for what would not come back unharmed: binary files, other encodings and very large files.
    Status load(const std::string& path);
    // Writes beside the file and takes its place when complete, with its permissions.
    Status save(const std::string& path);

    Status setBytes(std::string bytes);
    std::string bytes() const;  // as in the file, with its own line endings

    const std::string& text() const { return text_; }  // lines end in \n
    size_t cursor() const { return cursor_; }
    // Changes with every edit, so a view knows when its lines are old.
    size_t revision() const { return revision_; }
    bool isModified() const { return undo_.size() != savedAt_; }

    void moveTo(size_t position);
    void moveLeft();
    void moveRight();

    void insert(std::string_view typed);
    // Enter: the new line starts like the one before it.
    void insertLineBreak();
    void eraseBefore();
    void eraseAfter();

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

private:
    struct Edit {
        size_t at;
        std::string removed, added;
    };
    static constexpr size_t kNever = static_cast<size_t>(-1);

    size_t before(size_t position) const;
    size_t after(size_t position) const;
    void apply(Edit edit);
    // Letters typed in a row are undone together.
    bool joinsLast(const Edit& edit) const;
    void replace(size_t at, size_t length, const std::string& with);

    std::string text_;
    size_t cursor_ = 0, revision_ = 0;
    std::vector<Edit> undo_, redo_;
    size_t savedAt_ = 0;  // how many edits the file on disk has; kNever when that state is gone
    bool typing_ = false;  // the last thing that happened was typing
    bool windowsLines_ = false;
};

}  // namespace inode::viewers
