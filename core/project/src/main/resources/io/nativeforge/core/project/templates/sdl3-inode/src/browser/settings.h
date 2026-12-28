#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "browser/pane.h"

namespace inode::browser {

// What is remembered between runs.
struct Settings {
    ViewOptions view;
    bool alwaysTwoPanes = false;         // side by side in portrait too
    std::array<std::string, 2> folders;  // where the panes were; empty for the defaults
    std::vector<std::string> bookmarks;

    bool operator==(const Settings&) const = default;
};

// One "key=value" per line. Unknown keys are skipped, so older and newer versions read each other's files.
std::string serialize(const Settings& settings);
Settings parseSettings(std::string_view text);

class SettingsStore {
public:
    virtual ~SettingsStore() = default;
    virtual Settings load() = 0;
    virtual void save(const Settings& settings) = 0;
};

}  // namespace inode::browser
