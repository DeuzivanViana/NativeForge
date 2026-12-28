#include "browser/settings.h"

#include <algorithm>
#include <iterator>

namespace inode::browser {
namespace {

constexpr const char* kSortNames[] = {"name", "size", "date", "type"};

// A line per value: only the line break and the escape itself need escaping.
std::string escaped(std::string_view value) {
    std::string out;
    for (const char c : value) {
        if (c == '\n') out += "\\n";
        else if (c == '\\') out += "\\\\";
        else out += c;
    }
    return out;
}

std::string unescaped(std::string_view value) {
    std::string out;
    for (size_t i = 0; i < value.size(); i++) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            i++;
            out += value[i] == 'n' ? '\n' : value[i];
        } else {
            out += value[i];
        }
    }
    return out;
}

void apply(Settings& settings, std::string_view key, const std::string& value) {
    const bool on = value == "1";
    if (key == "sort") {
        const auto name = std::find(std::begin(kSortNames), std::end(kSortNames), value);
        if (name != std::end(kSortNames)) settings.view.order.key = static_cast<SortKey>(name - std::begin(kSortNames));
    } else if (key == "descending") {
        settings.view.order.descending = on;
    } else if (key == "hidden") {
        settings.view.showHidden = on;
    } else if (key == "two_panes") {
        settings.alwaysTwoPanes = on;
    } else if (key == "folder_a") {
        settings.folders[0] = value;
    } else if (key == "folder_b") {
        settings.folders[1] = value;
    } else if (key == "bookmark") {
        settings.bookmarks.push_back(value);
    }
}

}  // namespace

std::string serialize(const Settings& settings) {
    std::string out;
    const auto line = [&out](const char* key, std::string_view value) { out.append(key).append("=").append(escaped(value)).append("\n"); };
    line("sort", kSortNames[static_cast<size_t>(settings.view.order.key)]);
    line("descending", settings.view.order.descending ? "1" : "0");
    line("hidden", settings.view.showHidden ? "1" : "0");
    line("two_panes", settings.alwaysTwoPanes ? "1" : "0");
    line("folder_a", settings.folders[0]);
    line("folder_b", settings.folders[1]);
    for (const std::string& bookmark : settings.bookmarks) line("bookmark", bookmark);
    return out;
}

Settings parseSettings(std::string_view text) {
    Settings settings;
    while (!text.empty()) {
        const std::string_view line = text.substr(0, text.find('\n'));
        text.remove_prefix(std::min(text.size(), line.size() + 1));
        const size_t equals = line.find('=');
        if (equals != std::string_view::npos) apply(settings, line.substr(0, equals), unescaped(line.substr(equals + 1)));
    }
    return settings;
}

}  // namespace inode::browser
