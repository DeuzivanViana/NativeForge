#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace inode {

bool isValidUtf8(std::string_view text);
// Bytes from old ZIP tools (code page 437) turned into UTF-8.
std::string cp437ToUtf8(std::string_view bytes);
// Index of the start of the UTF-8 character that contains byte `index`.
size_t utf8Start(std::string_view text, size_t index);
// Removes the last UTF-8 character (for Backspace).
void popUtf8(std::string& text);

std::string toLower(std::string_view text);

}  // namespace inode
