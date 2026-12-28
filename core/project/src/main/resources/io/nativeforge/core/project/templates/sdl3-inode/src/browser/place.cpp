#include "browser/place.h"

#include "files/path.h"

namespace inode::browser {

Status Place::unpack(const Row& row, const std::string&, Progress&) const { return Status::failure(row.name + " cannot be unpacked"); }

std::vector<std::string> Place::conflicts(const std::vector<Row>& rows, const std::string& destination) const {
    std::vector<std::string> out;
    for (const Row& row : rows) {
        const std::string target = files::join(destination, row.name);
        if (target != realPath(row) && files::exists(target)) out.push_back(row.name);
    }
    return out;
}

Status Place::copyTo(const std::string& destination, const std::vector<Row>& rows, files::Conflict conflict, Progress& progress,
                     Report& report) const {
    std::vector<std::string> sources;
    for (const Row& row : rows) sources.push_back(realPath(row));
    return files::copy(sources, destination, conflict, progress, report);
}

std::vector<PlacePtr> ancestorsOf(const Place& place) {
    std::vector<PlacePtr> out;
    for (PlacePtr next = place.parent().place; next; next = next->parent().place) out.push_back(next);
    return out;
}

}  // namespace inode::browser
