#include "captions/languages.h"

#include <algorithm>
#include <array>

namespace kortavo::captions {
namespace {

constexpr std::array kLanguages = std::to_array<Language>({
    {"pt", "Português (Brasil)"}, {"en", "English"},   {"es", "Español"},   {"fr", "Français"},  {"de", "Deutsch"},          {"it", "Italiano"},
    {"ja", "日本語"},    {"ko", "한국어"},    {"zh", "中文"},      {"ru", "Русский"},   {"ar", "العربية"},          {"hi", "हिन्दी"},
    {"id", "Indonesia"}, {"tr", "Türkçe"},    {"vi", "Tiếng Việt"}, {"th", "ไทย"},       {"pl", "Polski"},           {"nl", "Nederlands"},
    {"uk", "Українська"}, {"ro", "Română"},   {"cs", "Čeština"},   {"el", "Ελληνικά"},  {"hu", "Magyar"},           {"sv", "Svenska"},
    {"da", "Dansk"},     {"no", "Norsk"},     {"fi", "Suomi"},     {"he", "עברית"},     {"ca", "Català"},           {"gl", "Galego"},
});

}  // namespace

std::span<const Language> languages() { return kLanguages; }

std::string_view languageName(std::string_view code) {
    if (code.empty()) return "Captions";
    const auto found = std::find_if(kLanguages.begin(), kLanguages.end(), [code](const Language& language) { return language.code == code; });
    return found == kLanguages.end() ? code : found->name;
}

bool writesSpaces(std::string_view code) {
    static constexpr std::array<std::string_view, 7> kWithout{"ja", "zh", "yue", "th", "lo", "km", "my"};
    return std::find(kWithout.begin(), kWithout.end(), code) == kWithout.end();
}

}  // namespace kortavo::captions
