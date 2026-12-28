#include "ui/recycling.h"

namespace inode::ui {

files::RecycleBin recycleBinOf(const Workbench& bench) {
    std::vector<std::string> roots;
    for (const browser::Volume& volume : bench.services().storage.volumes()) roots.push_back(volume.path);
    return files::RecycleBin(std::move(roots));
}

}  // namespace inode::ui
