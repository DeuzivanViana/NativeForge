#include "storage/project_store.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <set>

#include "base/files.h"
#include "storage/project_json.h"

namespace kortavo::storage {
namespace {

namespace fs = std::filesystem;

constexpr char kProjectFile[] = "project.json", kMedia[] = "media", kPreviews[] = "previews", kCover[] = "cover.png", kExports[] = "exports";

std::time_t toTime(fs::file_time_type time) {
    // C++20's clock_cast is missing in the C++ library of Android.
    const auto age = fs::file_time_type::clock::now() - time;
    return std::chrono::system_clock::to_time_t(std::chrono::system_clock::now() - std::chrono::duration_cast<std::chrono::system_clock::duration>(age));
}

}  // namespace

ProjectStore::ProjectStore(std::string root) : root_(std::move(root)) {
    std::error_code error;
    fs::create_directories(root_, error);
}

std::string ProjectStore::folder(const std::string& id) const { return files::join(root_, id); }
std::string ProjectStore::mediaFolder(const std::string& id) const { return files::join(folder(id), kMedia); }
std::string ProjectStore::previewFolder(const std::string& id) const { return files::join(folder(id), kPreviews); }
std::string ProjectStore::coverPath(const std::string& id) const { return files::join(folder(id), kCover); }

std::string ProjectStore::exportFolder() const {
    const std::string path = files::join(root_, kExports);
    std::error_code error;
    fs::create_directories(path, error);
    return path;
}

std::vector<ProjectSummary> ProjectStore::list() const {
    std::vector<ProjectSummary> projects;
    std::error_code error;
    for (const fs::directory_entry& entry : fs::directory_iterator(root_, error)) {
        const fs::path file = entry.path() / kProjectFile;
        const auto changed = fs::last_write_time(file, error);
        if (error) continue;
        const std::string id = entry.path().filename().string();
        timeline::Project project;
        if (!load(id, project).ok()) continue;
        projects.push_back({id, project.name, project.duration(), toTime(changed), coverPath(id)});
    }
    std::sort(projects.begin(), projects.end(), [](const auto& a, const auto& b) { return a.changed > b.changed; });
    return projects;
}

Status ProjectStore::create(const timeline::Project& project, std::string& id) {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    id = files::nameOf(files::freePath(root_, std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now).count())));
    std::error_code error;
    fs::create_directories(mediaFolder(id), error);
    if (error) return Status::failure("Could not make the project: " + error.message());
    return save(id, project);
}

Status ProjectStore::load(const std::string& id, timeline::Project& project) const {
    const auto json = files::read(files::join(folder(id), kProjectFile));
    if (!json) return Status::failure("The project cannot be read");
    if (Status status = fromJson(*json, project); !status.ok()) return status;
    for (timeline::Asset& asset : project.assets) {
        if (fs::path(asset.path).is_relative()) asset.path = files::join(folder(id), asset.path);
    }
    return Status::success();
}

Status ProjectStore::save(const std::string& id, const timeline::Project& project) const {
    timeline::Project saved = project;
    const std::string inside = folder(id) + '/';
    for (timeline::Asset& asset : saved.assets) {
        if (asset.path.starts_with(inside)) asset.path.erase(0, inside.size());
    }
    return files::write(files::join(folder(id), kProjectFile), toJson(saved));
}

Status ProjectStore::remove(const std::string& id) const {
    std::error_code error;
    fs::remove_all(folder(id), error);
    return error ? Status::failure("Could not delete the project: " + error.message()) : Status::success();
}

Status ProjectStore::duplicate(const std::string& id) const {
    timeline::Project project;
    if (Status status = load(id, project); !status.ok()) return status;
    const std::string copy = files::nameOf(files::freePath(root_, id));
    std::error_code error;
    fs::copy(folder(id), folder(copy), fs::copy_options::recursive, error);
    if (error) {
        fs::remove_all(folder(copy), error);
        return Status::failure("Could not copy the project: the storage may be full");
    }
    return rename(copy, project.name + " copy");
}

Status ProjectStore::rename(const std::string& id, const std::string& name) const {
    timeline::Project project;
    if (Status status = load(id, project); !status.ok()) return status;
    project.name = name;
    return save(id, project);
}

void ProjectStore::removeUnusedMedia(const std::string& id, const timeline::Project& project) const {
    std::set<std::string> used;
    for (const timeline::Track& track : project.tracks) {
        for (const timeline::Clip& clip : track.clips) {
            const auto* media = clip.as<timeline::MediaContent>();
            const timeline::Asset* asset = media == nullptr ? nullptr : project.asset(media->asset);
            if (asset == nullptr) continue;
            used.insert(files::nameOf(asset->path));
            // To turn it around again.
            if (const timeline::Asset* original = project.asset(asset->reversedOf)) used.insert(files::nameOf(original->path));
        }
    }
    std::error_code error;
    std::vector<fs::path> unused;
    for (const fs::directory_entry& entry : fs::directory_iterator(mediaFolder(id), error)) {
        if (entry.is_regular_file(error) && used.count(entry.path().filename().string()) == 0) unused.push_back(entry.path());
    }
    for (const fs::directory_entry& entry : fs::directory_iterator(previewFolder(id), error)) {
        // They are called like the file they belong to, and something more.
        const std::string name = entry.path().filename().string();
        if (std::none_of(used.begin(), used.end(), [&name](const std::string& file) { return name.starts_with(file + '.'); })) unused.push_back(entry.path());
    }
    for (const fs::path& path : unused) fs::remove(path, error);
}

}  // namespace kortavo::storage
