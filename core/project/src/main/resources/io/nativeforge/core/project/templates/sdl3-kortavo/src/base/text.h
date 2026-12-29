#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace kortavo {

std::string_view trimmed(std::string_view text);
// Pieces between white space, line breaks included.
std::vector<std::string> wordsOf(std::string_view text);
// The lines, without their line ends of any system.
std::vector<std::string> linesOf(std::string_view text);

// Where the character that contains byte `at` begins, and where the next one does. Text is UTF-8.
size_t characterStart(std::string_view text, size_t at);
size_t nextCharacter(std::string_view text, size_t at);
size_t characterCount(std::string_view text);
// Whether `part` is somewhere in the text, large and small letters of English being the same.
bool containsIgnoringCase(std::string_view text, std::string_view part);
// The text without bytes that are not UTF-8: files of others may hold anything.
std::string validUtf8(std::string_view text);

}  // namespace kortavo
