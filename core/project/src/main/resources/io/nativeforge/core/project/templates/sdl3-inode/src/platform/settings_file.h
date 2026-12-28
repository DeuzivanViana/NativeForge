#pragma once

#include "browser/settings.h"

namespace inode::platform {

// Keeps the settings in a small text file.
class SettingsFile final : public browser::SettingsStore {
public:
    explicit SettingsFile(std::string path) : path_(std::move(path)) {}
    browser::Settings load() override;
    void save(const browser::Settings& settings) override;

private:
    std::string path_;
};

}  // namespace inode::platform
