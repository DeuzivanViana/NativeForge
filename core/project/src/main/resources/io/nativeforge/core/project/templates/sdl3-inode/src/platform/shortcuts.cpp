#include "platform/shortcuts.h"

#include "files/listing.h"
#include "files/path.h"

namespace inode::platform {

void addShortcut(std::vector<browser::Volume>& shortcuts, std::string name, const std::string& path) {
    files::Item item;
    if (files::stat(path, item).ok() && item.directory) shortcuts.push_back({std::move(name), path});
}

std::vector<browser::Volume> wellKnownFolders(const std::string& root) {
    std::vector<browser::Volume> folders;
    for (const char* name : {"Download", "DCIM", "Pictures", "Documents", "Music", "Movies"}) addShortcut(folders, name, files::join(root, name));
    return folders;
}

}  // namespace inode::platform
