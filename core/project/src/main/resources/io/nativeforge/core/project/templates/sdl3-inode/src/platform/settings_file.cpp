#include "platform/settings_file.h"

#include <SDL3/SDL.h>

#include "files/file.h"
#include "files/operations.h"

namespace inode::platform {
namespace {

constexpr uint64_t kMostBytes = 1u << 20;  // more is not ours

}  // namespace

browser::Settings SettingsFile::load() {
    Status status;
    const files::File file = files::File::openRead(path_, status);
    if (!file.isOpen() || file.size() > kMostBytes) return {};  // the first run
    std::string text(static_cast<size_t>(file.size()), '\0');
    const long count = file.readAt(0, text.data(), text.size());
    text.resize(count > 0 ? static_cast<size_t>(count) : 0);
    return browser::parseSettings(text);
}

void SettingsFile::save(const browser::Settings& settings) {
    if (const Status status = files::saveFile(path_, browser::serialize(settings)); !status.ok()) SDL_Log("Settings: %s", status.message().c_str());
}

}  // namespace inode::platform
