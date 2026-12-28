#include "platform/settings_file.h"

#include <SDL3/SDL.h>

#include "files/file.h"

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
    // Written beside the old file and then renamed, so there is always a whole one.
    const std::string text = browser::serialize(settings), fresh = path_ + ".new";
    Status status;
    bool written = false;
    {
        files::File file = files::File::create(fresh, status);
        written = file.isOpen() && file.writeAll(text.data(), text.size());
    }
    if (!written || !SDL_RenamePath(fresh.c_str(), path_.c_str())) SDL_Log("Could not save the settings in %s", path_.c_str());
}

}  // namespace inode::platform
