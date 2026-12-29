#pragma once

#include <ctime>
#include <string>
#include <vector>

#include "base/pixels.h"
#include "base/status.h"
#include "timeline/project.h"

namespace kortavo::storage {

struct ProjectSummary {
    std::string id, name;
    Micros duration = 0;
    std::time_t changed = 0;
    std::string cover;  // path of a picture, which may not exist
};

// The projects of the program, each in a folder of its own with everything it uses:
//     <root>/<id>/project.json   what was edited
//     <root>/<id>/media/         the imported files
//     <root>/<id>/previews/      small pictures of them, for the timeline
//     <root>/<id>/cover.png      for the list
// Files inside the folder have relative paths, so a folder can be copied or moved.
class ProjectStore {
public:
    explicit ProjectStore(std::string root);

    std::vector<ProjectSummary> list() const;  // the last changed first
    Status create(const timeline::Project& project, std::string& id);
    Status load(const std::string& id, timeline::Project& project) const;
    Status save(const std::string& id, const timeline::Project& project) const;
    Status remove(const std::string& id) const;
    Status duplicate(const std::string& id) const;
    Status rename(const std::string& id, const std::string& name) const;
    // Deletes imported files that no part of the project uses any more. Only for when there is nothing to undo.
    void removeUnusedMedia(const std::string& id, const timeline::Project& project) const;

    std::string mediaFolder(const std::string& id) const;
    // Small pictures of the imported files, which can always be made again.
    std::string previewFolder(const std::string& id) const;
    std::string coverPath(const std::string& id) const;
    // For files on their way out, such as exports.
    std::string exportFolder() const;

private:
    std::string folder(const std::string& id) const;

    std::string root_;
};

}  // namespace kortavo::storage
