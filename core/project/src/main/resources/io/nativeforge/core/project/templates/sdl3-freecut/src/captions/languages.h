#pragma once

#include <span>
#include <string_view>

namespace freecut::captions {

struct Language {
    std::string_view code, name;  // ISO 639-1, and what its speakers call it
};

// The ones offered to choose from.
std::span<const Language> languages();
// The code itself for one that is not in the list, "Captions" for none.
std::string_view languageName(std::string_view code);
// Whether it puts spaces between words.
bool writesSpaces(std::string_view code);

}  // namespace freecut::captions
