#include "actions/support.h"

#include "base/format.h"
#include "files/path.h"

namespace inode::actions {

std::string nameOf(const Target& target) { return target.isOne() ? target.rows.front().name : format("%zu items", target.rows.size()); }

bool areOnDisk(const Target& target) {
    using Kind = browser::Place::Kind;
    return !target.rows.empty() && (target.in(Kind::Folder) || target.in(Kind::Search)) && target.isReal();
}

bool isOneOnDisk(const Target& target) { return target.isOne() && areOnDisk(target); }

bool isOneFileOnDisk(const Target& target) { return target.isOneFile() && areOnDisk(target); }

std::string folderOf(const Target& target) { return files::parentOf(target.place->realPath(target.rows.front())); }

void showChanged(Workbench& bench, const std::string& path) {
    bench.services().storage.announceChanges({path});
    bench.browser().reload();
    bench.browser().reveal(files::parentOf(path), std::string(files::nameOf(path)));
}

}  // namespace inode::actions
