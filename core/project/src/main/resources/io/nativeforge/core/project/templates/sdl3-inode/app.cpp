// The browser: two panels, navigation, the toolbar and the file actions behind it.
#include "app.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>

namespace inode {

using ui::Elide;
using ui::Font;
using ui::Rect;
namespace color = ui::color;

std::string Location::display() const {
    if (!archive) return folder;
    return inner.empty() ? folder + "!/" : folder + "!/" + inner;
}

namespace {

constexpr float kRowHeight = 54;  // in layout units
constexpr float kBarHeight = 46;
constexpr float kToolbarHeight = 54;

std::string archiveChild(const std::string& inner, const std::string& name) {
    return inner.empty() ? name : inner + "/" + name;
}

void sortRows(std::vector<Row>& rows, files::SortKey key, bool descending) {
    std::stable_sort(rows.begin(), rows.end(), [key, descending](const Row& x, const Row& y) {
        if (x.directory != y.directory) return x.directory;
        int order = 0;
        switch (key) {
            case files::SortKey::Name: break;
            case files::SortKey::Size: order = x.size < y.size ? -1 : x.size > y.size ? 1 : 0; break;
            case files::SortKey::Date: order = x.modified < y.modified ? -1 : x.modified > y.modified ? 1 : 0; break;
            case files::SortKey::Type: order = files::extensionOf(x.name).compare(files::extensionOf(y.name)); break;
        }
        if (order == 0) order = files::naturalCompare(x.name, y.name);
        return descending ? order > 0 : order < 0;
    });
}

bool canGoUp(const Location& location) {
    return location.inArchive() || location.folder != "/";
}

}  // namespace

// ---------------------------------------------------------------- life cycle

App::App(SDL_Window* window, SDL_Renderer* renderer) : window_(window), renderer_(renderer) {
    wakeEvent_ = SDL_RegisterEvents(1);
    layout();
}

App::~App() {
    job_.reset();  // cancels and joins the worker before anything it uses goes away
    closeViewer();
    text_.close();
}

void App::start() {
    access_.begin();
    // Files unpacked from archives last time are not needed any more.
    std::vector<files::Item> old;
    std::string scratch = platform::scratchFolder();
    if (files::list(scratch, true, old).ok()) {
        std::vector<std::string> paths;
        for (const auto& item : old) paths.push_back(files::join(scratch, item.name));
        Progress progress;
        Report ignored;
        (void)files::remove(paths, progress, ignored);
    }
    std::string root = platform::storageRoot();
    std::string downloads = files::join(root, "Download");
    struct stat info;
    panels_[0].location.folder = root;
    panels_[1].location.folder = ::stat(downloads.c_str(), &info) == 0 ? downloads : root;
    reloadAll();
}

void App::layout() {
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(renderer_, &w, &h);
    width_ = static_cast<float>(w);
    height_ = static_cast<float>(h);
    // One unit is 1/360 of the short side; a tablet counts as at most 480 dp (density = pixels
    // per dp), so text keeps a phone-like size and the extra room shows more rows.
    float density = std::max(1.0f, SDL_GetWindowDisplayScale(window_));
    unit_ = std::min(std::min(width_, height_), 480.0f * density) / 360.0f;

    // The safe area leaves out the status bar, rounded corners and camera cutouts.
    safe_ = {0, 0, width_, height_};
    SDL_Rect area;
    int windowW = 0, windowH = 0;
    if (SDL_GetWindowSafeArea(window_, &area) && SDL_GetWindowSize(window_, &windowW, &windowH) && windowW > 0) {
        float scale = width_ / static_cast<float>(windowW);
        safe_ = {area.x * scale, area.y * scale, area.w * scale, area.h * scale};
    }
    dual_ = safe_.w > safe_.h * 1.15f && safe_.w / unit_ > 560;
    if (std::fabs(unit_ - fontUnit_) > 0.01f) {
        if (!text_.open(renderer_, unit_)) SDL_Log("No TrueType font found: using SDL's debug font");
        fontUnit_ = unit_;
    }
    pointer_.setSlop(9 * unit_);
    if (screen_ == Screen::Image) fitImage();
    textView_.columns = 0;  // wrap the text viewer again
}

bool App::animating() const {
    return flingVelocity_ != 0 || job_ != nullptr || pointer_.pressed() || SDL_GetTicks() < toastUntil_ ||
           access_.state() == platform::Access::Asking;
}

// ---------------------------------------------------------------- navigation

void App::reloadAll() {
    reload(panels_[0]);
    reload(panels_[1]);
}

void App::reload(Panel& panel) {
    panel.rows.clear();
    panel.error.clear();
    panel.hasSpace = false;
    const Location& location = panel.location;
    if (location.inArchive()) {
        const archive::Archive& archive = *location.archive;
        for (size_t index : archive.children(location.inner)) {
            const archive::Entry& entry = archive.entries()[index];
            Row row;
            row.name = entry.name();
            if (!showHidden_ && row.name[0] == '.') continue;
            row.directory = entry.directory;
            row.symlink = entry.symlink;
            row.size = entry.size;
            row.packed = entry.packedSize;
            row.modified = entry.modified;
            row.mode = entry.mode;
            row.entry = index;
            panel.rows.push_back(std::move(row));
        }
    } else {
        std::vector<files::Item> items;
        Status status = files::list(location.folder, showHidden_, items);
        if (!status.ok()) panel.error = status.message();
        for (auto& item : items) {
            Row row;
            row.name = std::move(item.name);
            row.directory = item.directory;
            row.symlink = item.symlink;
            row.broken = item.broken;
            row.size = item.size;
            row.modified = item.modified;
            row.mode = item.mode;
            panel.rows.push_back(std::move(row));
        }
        panel.hasSpace = files::spaceOf(location.folder, panel.space);
    }
    for (auto& row : panel.rows) {
        row.kind = files::kindOf(row.name, row.directory);
        row.badge = files::badgeOf(row.name);
    }
    sortRows(panel.rows, sortKey_, sortDescending_);

    // Forget selected names that are gone.
    for (auto it = panel.selected.begin(); it != panel.selected.end();) {
        bool present = std::any_of(panel.rows.begin(), panel.rows.end(), [&](const Row& row) { return row.name == *it; });
        it = present ? std::next(it) : panel.selected.erase(it);
    }
    if (!panel.reveal.empty()) {
        for (size_t i = 0; i < panel.rows.size(); i++) {
            if (panel.rows[i].name != panel.reveal) continue;
            size_t visual = i + (canGoUp(location) ? 1 : 0);
            panel.scroll = std::max(0.0f, (static_cast<float>(visual) - 2) * kRowHeight * unit_);
            break;
        }
        panel.reveal.clear();
    }
}

void App::open(Panel& panel, Location location, bool remember) {
    if (remember) {
        panel.history.emplace_back(panel.location, panel.scroll);
        if (panel.history.size() > 64) panel.history.erase(panel.history.begin());
    }
    panel.location = std::move(location);
    panel.scroll = 0;
    panel.selected.clear();
    reload(panel);
}

void App::goUp(Panel& panel) {
    const Location& here = panel.location;
    if (here.inArchive() && !here.inner.empty()) {
        Location up = here;
        size_t slash = here.inner.find_last_of('/');
        panel.reveal = here.inner.substr(slash == std::string::npos ? 0 : slash + 1);
        up.inner = slash == std::string::npos ? std::string() : here.inner.substr(0, slash);
        open(panel, std::move(up));
    } else if (here.inArchive()) {
        // Leaving the archive: back to where it was opened (a folder, or the outer archive).
        Location up = here.outer ? *here.outer : Location{files::parentOf(here.folder), nullptr, {}, nullptr};
        panel.reveal = std::string(files::nameOf(here.folder));
        open(panel, std::move(up));
    } else if (here.folder != "/") {
        panel.reveal = std::string(files::nameOf(here.folder));
        open(panel, Location{files::parentOf(here.folder), nullptr, {}, nullptr});
    }
}

bool App::goBack() {
    if (dialog_) {
        closeDialog();
        return true;
    }
    if (screen_ != Screen::Browser) {
        closeViewer();
        return true;
    }
    Panel& panel = active();
    if (!panel.selected.empty()) {
        panel.selected.clear();
        return true;
    }
    if (panel.history.empty()) return false;
    auto [location, scroll] = std::move(panel.history.back());
    panel.history.pop_back();
    panel.location = std::move(location);
    panel.selected.clear();
    reload(panel);
    panel.scroll = scroll;
    return true;
}

std::string App::pathOf(const Panel& panel, const Row& row) const {
    if (panel.location.inArchive()) return panel.location.folder + "!/" + archiveChild(panel.location.inner, row.name);
    return files::join(panel.location.folder, row.name);
}

std::vector<std::string> App::selectedPaths(const Panel& panel) const {
    std::vector<std::string> out;
    for (const auto& row : panel.rows) {
        if (panel.selected.count(row.name) != 0) out.push_back(files::join(panel.location.folder, row.name));
    }
    return out;
}

std::vector<size_t> App::selectedEntries(const Panel& panel) const {
    std::vector<size_t> out;
    for (const auto& row : panel.rows) {
        if (panel.selected.count(row.name) != 0) out.push_back(row.entry);
    }
    return out;
}

void App::toggle(Panel& panel, const std::string& name) {
    if (!panel.selected.erase(name)) panel.selected.insert(name);
}

void App::activate(int panelIndex, const Row& row) {
    active_ = panelIndex;
    Panel& panel = panels_[static_cast<size_t>(panelIndex)];
    if (!panel.selected.empty()) {  // while selecting, taps select
        toggle(panel, row.name);
        return;
    }
    if (panel.location.inArchive()) {
        if (row.directory) {
            Location inside = panel.location;
            inside.inner = archiveChild(inside.inner, row.name);
            open(panel, std::move(inside));
        } else {
            openEntry(panel, row);
        }
        return;
    }
    std::string path = files::join(panel.location.folder, row.name);
    if (row.directory) {
        if (row.broken) toast("This link points to a folder that is gone", true);
        else open(panel, Location{path, nullptr, {}, nullptr});
        return;
    }
    openFile(panel, path, row.kind);
}

void App::openFile(Panel& panel, const std::string& path, files::Kind kind) {
    if (kind == files::Kind::Other || kind == files::Kind::Document) {
        files::Kind sniffed = files::sniff(path);  // no telling extension: look at the bytes
        if (sniffed != files::Kind::Other) kind = sniffed;
    }
    switch (kind) {
        case files::Kind::Image: {
            std::vector<std::string> pictures;
            if (!panel.location.inArchive() && files::parentOf(path) == panel.location.folder) {
                for (const auto& row : panel.rows) {
                    if (row.kind == files::Kind::Image) pictures.push_back(files::join(panel.location.folder, row.name));
                }
            }
            viewImage(path, std::move(pictures));
            return;
        }
        case files::Kind::Text:
        case files::Kind::Code:
            viewText(path);
            return;
        case files::Kind::Archive:
        case files::Kind::Package:
            openArchive(panel, path);
            return;
        default:
            openAsMenu(panel, path);
            return;
    }
}

void App::openArchive(Panel& panel, const std::string& path) {
    size_t index = static_cast<size_t>(&panel - panels_.data());
    auto from = std::make_shared<const Location>(panel.location);
    auto result = std::make_shared<std::shared_ptr<const archive::Archive>>();
    runJob(
        "Reading " + std::string(files::nameOf(path)),
        [path, result](Progress& progress) {
            Status status;
            *result = archive::open(path, progress, status);
            return status;
        },
        [this, index, path, from, result](const Status& status) {
            if (!status.ok()) {
                if (!status.wasCancelled()) toast(status.message(), true);
                return;
            }
            active_ = static_cast<int>(index);
            open(panels_[index], Location{path, *result, {}, from});
        });
}

void App::unpackThen(Panel& panel, const Row& row, std::function<void(const std::string&)> then) {
    auto archive = panel.location.archive;
    if (!archive || row.directory) return;
    static unsigned counter = 0;
    // A folder per unpacked file, so two entries with the same name never collide.
    std::string folder = files::join(platform::scratchFolder(), std::to_string(SDL_GetTicks()) + "-" + std::to_string(++counter));
    if (::mkdir(folder.c_str(), 0700) != 0) {
        toast(Status::fromErrno("Cannot create " + folder, errno).message(), true);
        return;
    }
    std::string target = files::join(folder, row.name);
    size_t entry = row.entry;
    runJob(
        "Unpacking " + row.name,
        [archive, entry, target](Progress& progress) {
            progress.setTotals(archive->entries()[entry].size, 1);
            return archive->extractFile(archive->entries()[entry], target, progress);
        },
        [this, target, then = std::move(then)](const Status& status) {
            if (!status.ok()) {
                if (!status.wasCancelled()) toast(status.message(), true);
                return;
            }
            then(target);
        });
}

void App::openEntry(Panel& panel, const Row& row) {
    size_t index = static_cast<size_t>(&panel - panels_.data());
    unpackThen(panel, row, [this, index](const std::string& path) { openFile(panels_[index], path, files::kindOf(path, false)); });
}

// ---------------------------------------------------------------- actions

void App::copyOrMove(bool move) {
    Panel& from = active();
    Panel& to = other();
    if (to.location.inArchive()) {
        toast("The other panel is inside an archive, and archives are read-only here", true);
        return;
    }
    if (from.selected.empty()) return;
    if (from.location.inArchive()) {
        extractTo(from, selectedEntries(from), to.location.folder);
        return;
    }
    std::vector<std::string> sources = selectedPaths(from);
    std::string destination = to.location.folder;
    auto run = [this, sources, destination, move](Conflict conflict) {
        auto result = std::make_shared<Report>();
        runJob(
            move ? "Moving" : "Copying",
            [=](Progress& progress) {
                return move ? files::move(sources, destination, conflict, progress, *result)
                            : files::copy(sources, destination, conflict, progress, *result);
            },
            [this, result, move](const Status& status) {
                report(move ? "Moved" : "Copied", status, *result);
                reloadAll();
            });
    };
    from.selected.clear();
    std::vector<std::string> existing = files::conflicts(sources, destination);
    if (existing.empty()) run(Conflict::KeepBoth);
    else askConflict(std::move(existing), run);
}

void App::extractTo(Panel& from, std::vector<size_t> entries, const std::string& destination) {
    auto archive = from.location.archive;
    std::string base = from.location.inner;
    std::vector<std::string> existing;
    for (size_t entry : entries) {
        std::string target = files::join(destination, archive->entries()[entry].name());
        if (::access(target.c_str(), F_OK) == 0) existing.emplace_back(archive->entries()[entry].name());
    }
    from.selected.clear();
    auto run = [this, archive, entries, base, destination](Conflict conflict) {
        auto result = std::make_shared<Report>();
        runJob(
            "Extracting",
            [=](Progress& progress) { return archive->extract(entries, base, destination, conflict, progress, *result); },
            [this, result](const Status& status) {
                report("Extracted", status, *result);
                reloadAll();
            });
    };
    if (existing.empty()) run(Conflict::KeepBoth);
    else askConflict(std::move(existing), run);
}

void App::extractArchive(const std::string& archivePath, const std::string& destination) {
    // Into a new folder named after the archive ("app" for app.apk), so nothing is mixed up.
    std::string name(files::nameOf(archivePath));
    std::string lower = toLower(name);
    for (const char* suffix : {".tar.gz", ".tgz", ".gz", ".tar"}) {
        size_t length = std::char_traits<char>::length(suffix);
        if (lower.size() > length && lower.compare(lower.size() - length, length, suffix) == 0) {
            name.resize(name.size() - length);
            break;
        }
    }
    if (name == std::string(files::nameOf(archivePath))) {
        size_t dot = name.find_last_of('.');
        if (dot != std::string::npos && dot > 0) name.resize(dot);
    }
    std::string folder = files::join(destination, files::uniqueName(destination, name));
    auto result = std::make_shared<Report>();
    runJob(
        "Extracting " + std::string(files::nameOf(archivePath)),
        [archivePath, folder, result](Progress& progress) {
            Status status;
            auto archive = archive::open(archivePath, progress, status);
            if (!archive) return status;
            std::vector<size_t> all = archive->children("");
            if (::mkdir(folder.c_str(), 0775) != 0) return Status::fromErrno("Cannot create " + folder, errno);
            progress.restart();  // opening counted compressed bytes; now count what is written
            return archive->extract(all, "", folder, Conflict::Overwrite, progress, *result);
        },
        [this, result, folder](const Status& status) {
            report("Extracted", status, *result);
            for (auto& panel : panels_) {
                if (panel.location.folder == files::parentOf(folder)) panel.reveal = std::string(files::nameOf(folder));
            }
            reloadAll();
        });
}

void App::deleteSelection() {
    Panel& panel = active();
    if (panel.location.inArchive() || panel.selected.empty()) return;
    std::vector<std::string> paths = selectedPaths(panel);
    std::string message = paths.size() == 1
        ? "Delete \"" + std::string(files::nameOf(paths[0])) + "\"? This cannot be undone."
        : "Delete " + std::to_string(paths.size()) + " items? Folders are deleted with everything inside. This cannot be undone.";
    showConfirm("Delete", message, "Delete", [this, paths] {
        active().selected.clear();
        auto result = std::make_shared<Report>();
        runJob(
            "Deleting",
            [paths, result](Progress& progress) { return files::remove(paths, progress, *result); },
            [this, result](const Status& status) {
                report("Deleted", status, *result);
                reloadAll();
            });
    }, true);
}

void App::renameRow(const std::string& name) {
    Panel& panel = active();
    if (panel.location.inArchive()) return;
    std::string folder = panel.location.folder;
    showPrompt("Rename", name, [this, folder, name](const std::string& wanted) {
        Status status = files::checkName(wanted);
        if (!status.ok()) return status;
        status = files::rename(files::join(folder, name), files::join(folder, wanted));
        if (!status.ok()) return status;
        active().selected.clear();
        for (auto& panel : panels_) {
            if (panel.location.folder == folder && !panel.location.inArchive()) panel.reveal = wanted;
        }
        reloadAll();
        return Status::success();
    });
}

void App::newItem(bool folder) {
    Panel& panel = active();
    if (panel.location.inArchive()) {
        toast("Archives are read-only here", true);
        return;
    }
    std::string where = panel.location.folder;
    showPrompt(folder ? "New folder" : "New file", files::uniqueName(where, folder ? "New folder" : "new.txt"),
               [this, where, folder](const std::string& name) {
                   Status status = files::checkName(name);
                   if (!status.ok()) return status;
                   std::string path = files::join(where, name);
                   status = folder ? files::makeFolder(path) : files::makeFile(path);
                   if (!status.ok()) return status;
                   active().reveal = name;
                   reloadAll();
                   return Status::success();
               });
}

void App::properties(Panel& panel, const Row& row) {
    using Facts = std::vector<std::pair<std::string, std::string>>;
    if (panel.location.inArchive()) {
        const archive::Entry& entry = panel.location.archive->entries()[row.entry];
        Facts facts = {{"Name", row.name}, {"Inside", panel.location.display()}};
        if (entry.directory) {
            facts.emplace_back("Type", entry.implicit ? "Folder (implied by the paths inside)" : "Folder");
        } else {
            facts.emplace_back("Type", files::kindName(row.kind));
            facts.emplace_back("Size", formatSize(entry.size) + "  (" + formatCount(entry.size) + " bytes)");
            facts.emplace_back("Stored", formatSize(entry.packedSize) + "  (" + formatCount(entry.packedSize) + " bytes)");
            if (entry.size > 0 && panel.location.archive->format() == archive::Format::Zip) {
                facts.emplace_back("Ratio", format("%.1f%% of the original", 100.0 * static_cast<double>(entry.packedSize) / static_cast<double>(entry.size)));
                facts.emplace_back("Method", entry.method == 0 ? "stored (0)" : entry.method == 8 ? "deflate (8)" : format("method %u", entry.method));
                facts.emplace_back("CRC-32", format("%08X", entry.crc));
                facts.emplace_back("Offset", format("0x%llX", static_cast<unsigned long long>(entry.offset)));
            }
        }
        if (entry.symlink) facts.emplace_back("Link to", entry.linkTarget.empty() ? "(stored in the data)" : entry.linkTarget);
        if (entry.mode != 0) facts.emplace_back("Mode", formatOctal(entry.mode));
        if (entry.encrypted) facts.emplace_back("Encrypted", "yes (cannot be read here)");
        facts.emplace_back("Modified", formatTime(entry.modified));
        showInfo("Properties", std::move(facts));
        return;
    }
    std::string path = files::join(panel.location.folder, row.name);
    files::Item item;
    Status status = files::stat(path, item);
    if (!status.ok()) {
        toast(status.message(), true);
        return;
    }
    struct stat info {};
    ::lstat(path.c_str(), &info);
    Facts facts = {{"Name", row.name}, {"Folder", panel.location.folder}};
    if (item.symlink) {
        char target[4096];
        ssize_t length = ::readlink(path.c_str(), target, sizeof target - 1);
        facts.emplace_back("Link to", length > 0 ? std::string(target, static_cast<size_t>(length)) : "?");
        if (item.broken) facts.emplace_back("Target", "missing (broken link)");
    }
    facts.emplace_back("Type", item.directory ? "Folder" : files::kindName(row.kind == files::Kind::Other ? files::sniff(path) : row.kind));
    if (!item.directory) facts.emplace_back("Size", formatSize(item.size) + "  (" + formatCount(item.size) + " bytes)");
    facts.emplace_back("Modified", formatTime(info.st_mtime));
    facts.emplace_back("Accessed", formatTime(info.st_atime));
    facts.emplace_back("Changed", formatTime(info.st_ctime));
    facts.emplace_back("Permissions", formatPermissions(info.st_mode) + "  " + formatOctal(info.st_mode));
    facts.emplace_back("Owner", format("uid %u, gid %u", static_cast<unsigned>(info.st_uid), static_cast<unsigned>(info.st_gid)));
    facts.emplace_back("Inode", format("%llu on device %llu, %llu links", static_cast<unsigned long long>(info.st_ino),
                                       static_cast<unsigned long long>(info.st_dev), static_cast<unsigned long long>(info.st_nlink)));
    if (!item.directory || item.symlink) {
        showInfo("Properties", std::move(facts));
        return;
    }
    // A folder's size means walking everything inside it: on the worker thread.
    auto totals = std::make_shared<files::Totals>();
    runJob(
        "Measuring " + row.name,
        [path, totals](Progress& progress) { return files::measure({path}, *totals, progress); },
        [this, facts, totals](const Status& result) mutable {
            if (result.wasCancelled()) return;
            facts.emplace_back("Contents", formatSize(totals->bytes) + "  (" + formatCount(totals->bytes) + " bytes)");
            facts.emplace_back("Inside", formatCount(totals->files) + " files, " + formatCount(totals->folders - 1) + " folders" +
                                             (totals->links ? ", " + formatCount(totals->links) + " links" : ""));
            if (!result.ok()) facts.emplace_back("Note", result.message());
            showInfo("Properties", std::move(facts));
        });
}

void App::archiveInfo(Panel& panel) {
    if (!panel.location.inArchive()) return;
    const archive::Archive& archive = *panel.location.archive;
    size_t files = 0, folders = 0;
    for (const auto& entry : archive.entries()) (entry.directory ? folders : files)++;
    std::vector<std::pair<std::string, std::string>> facts = {
        {"File", archive.file()},
        {"Format", archive::formatName(archive.format())},
        {"Entries", formatCount(files) + " files, " + formatCount(folders) + " folders"},
        {"Size", formatSize(archive.totalSize())},
    };
    if (archive.format() == archive::Format::Zip && archive.totalSize() > 0) {
        facts.emplace_back("Compressed", formatSize(archive.totalPacked()) +
                                             format("  (%.1f%%)", 100.0 * static_cast<double>(archive.totalPacked()) / static_cast<double>(archive.totalSize())));
    }
    for (const auto& note : archive.notes()) facts.emplace_back("Note", note);
    showInfo("Archive", std::move(facts));
}

void App::handOff(const std::string& path, bool share) {
    platform::Handoff result = share ? platform::share(path) : platform::openWith(path);
    if (result != platform::Handoff::Shown) toast(platform::describe(result), true);
}

void App::goToPath() {
    showPrompt("Go to folder", active().location.inArchive() ? active().location.outer ? active().location.outer->folder : "/" : active().location.folder,
               [this](const std::string& wanted) {
                   std::string path = wanted;
                   while (path.size() > 1 && path.back() == '/') path.pop_back();
                   if (path.empty() || path[0] != '/') return Status::failure("Type a full path, starting with /");
                   files::Item item;
                   Status status = files::stat(path, item);
                   if (!status.ok()) return status;
                   if (item.directory) {
                       open(active(), Location{path, nullptr, {}, nullptr});
                   } else {
                       active().reveal = std::string(files::nameOf(path));
                       open(active(), Location{files::parentOf(path), nullptr, {}, nullptr});
                   }
                   return Status::success();
               });
}

// ---------------------------------------------------------------- input

void App::handle(SDL_Event& event) {
    SDL_ConvertEventToRenderCoordinates(renderer_, &event);
    Uint64 now = SDL_GetTicks();
    switch (event.type) {
        case SDL_EVENT_QUIT:
            running_ = false;
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
            layout();
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            // Back from the settings or another app: permissions and files may have changed.
            access_.refresh();
            if (!active().location.inArchive()) reload(active());
            if (!other().location.inArchive()) reload(other());
            break;
        case SDL_EVENT_KEY_DOWN:
            if (dialog_) {
                key(event.key.key);
            } else if (job_) {
                if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) job_->progress().cancel();
            } else if (screen_ != Screen::Browser) {
                viewerKey(event.key.key);
            } else {
                switch (event.key.key) {
                    case SDLK_AC_BACK:
                    case SDLK_ESCAPE:
                    case SDLK_BACKSPACE:
                        if (!goBack()) {
                            if (now - lastBack_ < 2000) {
                                running_ = false;
                            } else {
                                lastBack_ = now;
                                toast("Press Back again to leave");
                            }
                        }
                        break;
                    case SDLK_TAB: active_ = 1 - active_; break;
                    case SDLK_F5: reloadAll(); break;
                    case SDLK_DELETE: deleteSelection(); break;
                    case SDLK_DOWN: active().scroll += kRowHeight * unit_; break;
                    case SDLK_UP: active().scroll = std::max(0.0f, active().scroll - kRowHeight * unit_); break;
                    default: break;
                }
            }
            break;
        case SDL_EVENT_TEXT_INPUT:
            typed(event.text.text);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (event.button.button != SDL_BUTTON_LEFT || (screen_ == Screen::Image && image_.pinched)) break;
            pointer_.down(event.button.x, event.button.y, now);
            flingVelocity_ = 0;
            dragOffset_ = nullptr;
            canvas_.scrollAt(event.button.x, event.button.y, &dragOffset_, &dragMax_);
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            if (!pointer_.pressed() || (screen_ == Screen::Image && image_.pinched)) break;
            SDL_FPoint delta = pointer_.move(event.motion.x, event.motion.y, now);
            if (screen_ == Screen::Image && !dialog_ && !job_) {
                if (image_.zoom > image_.fitZoom * 1.01f) {
                    image_.x += delta.x;
                    image_.y += delta.y;
                }
            } else if (dragOffset_ != nullptr) {
                *dragOffset_ = std::clamp(*dragOffset_ - delta.y, 0.0f, dragMax_);
            }
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            if (event.button.button != SDL_BUTTON_LEFT) break;
            if (screen_ == Screen::Image && image_.pinched) {
                pointer_.cancel();
                break;
            }
            ui::Pointer::Release release = pointer_.up(event.button.x, event.button.y, now);
            if (release == ui::Pointer::Release::Tap) {
                bool hit = canvas_.tap(event.button.x, event.button.y);
                if (!hit && screen_ == Screen::Image) {
                    // Double tap: switch between fitting the screen and 1:1 (or 3x for small pictures).
                    if (now - image_.lastTap < 320) {
                        float target = image_.zoom > image_.fitZoom * 1.01f ? image_.fitZoom
                                                                            : std::max(1.0f, image_.fitZoom * 3);
                        float scale = target / image_.zoom;
                        image_.x = event.button.x - (event.button.x - image_.x) * scale;
                        image_.y = event.button.y - (event.button.y - image_.y) * scale;
                        image_.zoom = target;
                        if (target == image_.fitZoom) fitImage();
                        image_.lastTap = 0;
                    } else {
                        image_.lastTap = now;
                    }
                }
            } else if (release == ui::Pointer::Release::Drag) {
                if (screen_ == Screen::Image && !dialog_ && image_.zoom <= image_.fitZoom * 1.01f) {
                    float dx = event.button.x - pointer_.start().x;
                    if (std::fabs(dx) > width_ * 0.18f) stepImage(dx < 0 ? 1 : -1);  // swipe to the next picture
                } else if (dragOffset_ != nullptr) {
                    flingVelocity_ = pointer_.velocityY();
                }
            }
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            float x = event.wheel.mouse_x, y = event.wheel.mouse_y;
            if (screen_ == Screen::Image && !dialog_) {
                float scale = event.wheel.y > 0 ? 1.15f : 1 / 1.15f;
                image_.x = x - (x - image_.x) * scale;
                image_.y = y - (y - image_.y) * scale;
                image_.zoom *= scale;
                break;
            }
            float* offset = nullptr;
            float max = 0;
            if (canvas_.scrollAt(x, y, &offset, &max)) *offset = std::clamp(*offset - event.wheel.y * 3 * kRowHeight * unit_, 0.0f, max);
            break;
        }
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (screen_ == Screen::Image && !dialog_) imageFinger(event);
            break;
        default:
            break;
    }
}

void App::update() {
    Uint64 now = SDL_GetTicks();
    float seconds = lastUpdate_ == 0 ? 0 : static_cast<float>(now - lastUpdate_) / 1000.0f;
    lastUpdate_ = now;

    platform::Access before = access_.state();
    access_.update();
    if (before != platform::Access::Granted && access_.state() == platform::Access::Granted) reloadAll();

    if (pointer_.longPressDue(now)) {
        SDL_FPoint start = pointer_.start();
        canvas_.longPress(start.x, start.y);
    }
    if (flingVelocity_ != 0 && !pointer_.pressed() && dragOffset_ != nullptr) {
        float previous = *dragOffset_;
        *dragOffset_ = std::clamp(*dragOffset_ - flingVelocity_ * seconds, 0.0f, dragMax_);
        flingVelocity_ *= std::pow(0.04f, seconds);  // loses 96% of its speed per second
        if (std::fabs(flingVelocity_) < 30 * unit_ || *dragOffset_ == previous) flingVelocity_ = 0;
    }
    if (job_ && job_->finished()) {
        std::unique_ptr<Job> finished = std::move(job_);
        finished->complete();  // may start the next job (unpack, then open)
    }
}

// ---------------------------------------------------------------- drawing

void App::draw() {
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    canvas_.begin(renderer_, text_, unit_);
    switch (screen_) {
        case Screen::Browser: drawBrowser(); break;
        case Screen::Image: drawImage(); break;
        case Screen::Text: drawTextView(); break;
        case Screen::Hex: drawHex(); break;
    }
    drawToast();
    if (dialog_) drawDialog();
    if (job_) drawJob();
    canvas_.end();
    SDL_RenderPresent(renderer_);
}

void App::drawBrowser() {
    Rect area = safe_;
    Rect top{area.x, area.y, area.w, kBarHeight * unit_};
    Rect bottom{area.x, area.bottom() - kToolbarHeight * unit_, area.w, kToolbarHeight * unit_};
    Rect content{area.x, top.bottom(), area.w, bottom.y - top.bottom()};
    // Paint the status bar and cutout area like the bars, not as holes.
    canvas_.fill({0, 0, width_, area.y}, color::surface);
    canvas_.fill({0, area.bottom(), width_, height_ - area.bottom()}, color::surface);
    drawTopBar(top);
    if (access_.state() != platform::Access::Granted) drawAccessBanner(content);
    if (dual_) {
        float half = std::floor(content.w / 2);
        drawPanel(0, {content.x, content.y, half, content.h});
        canvas_.vline(content.x + half, content.y, content.h, color::line);
        drawPanel(1, {content.x + half + 1, content.y, content.w - half - 1, content.h});
    } else {
        drawPanel(active_, content);
    }
    drawToolbar(bottom);
}

void App::drawTopBar(const Rect& rect) {
    canvas_.fill(rect, color::surface);
    canvas_.hline(rect.x, rect.bottom() - 1, rect.w, color::line);
    float x = rect.x + canvas_.u(14);
    // The mark: a block cursor and the name.
    float cursorH = text_.height(Font::Title) * 0.8f;
    canvas_.fill({x, rect.y + (rect.h - cursorH) / 2, canvas_.u(7), cursorH}, color::accent);
    x += canvas_.u(13);
    x += canvas_.label(Font::Title, "inode", x, rect.y + (rect.h - text_.height(Font::Title)) / 2, color::bright) + canvas_.u(16);
    if (dual_) {
        static const char* const keys[] = {"name", "size", "date", "type"};
        std::string state = std::string("sort: ") + keys[static_cast<int>(sortKey_)] + (sortDescending_ ? " desc" : "") +
                            (showHidden_ ? "  |  hidden: shown" : "");
        canvas_.label(Font::Small, state, rect.right() - canvas_.u(14) - text_.width(Font::Small, state),
                      rect.y + (rect.h - text_.height(Font::Small)) / 2, color::muted);
        return;
    }
    // Portrait: the panels are tabs.
    float tabsW = rect.right() - x - canvas_.u(8);
    for (int i = 0; i < 2; i++) {
        Rect tab{x + tabsW / 2 * static_cast<float>(i), rect.y, tabsW / 2, rect.h};
        const Panel& panel = panels_[static_cast<size_t>(i)];
        std::string name = panel.location.inArchive()
            ? std::string(files::nameOf(panel.location.folder)) + (panel.location.inner.empty() ? "" : "!/" + std::string(files::nameOf(panel.location.inner)))
            : std::string(files::nameOf(panel.location.folder));
        if (name.empty()) name = "/";
        bool here = i == active_;
        std::string label = std::string(i == 0 ? "A " : "B ") + name;
        canvas_.label(Font::Body, label, tab.x + canvas_.u(8), tab.y + (tab.h - text_.height(Font::Body)) / 2,
                      here ? color::bright : color::muted, tab.w - canvas_.u(16), Elide::Middle);
        if (here) canvas_.fill({tab.x + canvas_.u(6), tab.bottom() - canvas_.u(3), tab.w - canvas_.u(12), canvas_.u(3)}, color::accent);
        canvas_.onTap(tab, [this, i] { active_ = i; });
    }
}

void App::drawAccessBanner(Rect& rect) {
    float pad = canvas_.u(12), inner = rect.w - 2 * pad - canvas_.u(8);
    float textH = canvas_.paragraph(Font::Small, access_.explanation(), 0, 0, inner, color::text, false);
    bool asking = access_.state() == platform::Access::Asking;
    float height = textH + pad * 2 + (asking ? 0 : canvas_.u(42));
    Rect card{rect.x, rect.y, rect.w, height};
    canvas_.fill(card, color::raised);
    canvas_.fill({card.x, card.y, canvas_.u(4), card.h}, color::accent);
    canvas_.paragraph(Font::Small, access_.explanation(), card.x + pad + canvas_.u(4), card.y + pad, inner, color::text);
    if (!asking) {
        float y = card.y + pad + textH + canvas_.u(6);
        float x = card.x + pad + canvas_.u(4);
        const char* allow = access_.allFilesMode() ? "Allow all files access" : "Ask again";
        x += canvas_.button({x, y, canvas_.buttonWidth(allow), canvas_.u(32)}, allow, [this] { access_.request(); }, true).w + canvas_.u(8);
        if (!access_.allFilesMode()) {
            canvas_.button({x, y, canvas_.buttonWidth("App settings"), canvas_.u(32)}, "App settings", [this] { access_.openAppSettings(); });
        }
    }
    rect.y += height;
    rect.h -= height;
}

void App::drawPanel(int index, const Rect& rect) {
    Panel& panel = panels_[static_cast<size_t>(index)];
    bool isActive = index == active_;
    const Location& location = panel.location;
    float pad = canvas_.u(12);

    // Path bar: Up, then the path (tap for the folders above it).
    Rect bar{rect.x, rect.y, rect.w, canvas_.u(38)};
    if (dual_ && isActive) canvas_.fill({bar.x, bar.y, bar.w, canvas_.u(2)}, color::accent);
    Rect up{bar.x, bar.y, canvas_.u(44), bar.h};
    bool upEnabled = canGoUp(location);
    canvas_.labelIn(up, Font::Title, "\xE2\x80\xB9", upEnabled ? color::text : color::faint);  // ‹
    std::string path = location.display();
    canvas_.label(Font::Small, path, up.right(), bar.y + (bar.h - text_.height(Font::Small)) / 2,
                  isActive ? color::accent : color::text, bar.right() - up.right() - pad, Elide::Middle);
    canvas_.onTap({up.right(), bar.y, bar.w - up.w, bar.h}, [this, index] {
        active_ = index;
        pathMenu(index);
    });
    if (upEnabled) {
        canvas_.onTap(up, [this, index] {
            active_ = index;
            goUp(panels_[static_cast<size_t>(index)]);
        });
    }

    // Summary line: counts and free space, or the archive, or the selection.
    Rect info{rect.x, bar.bottom(), rect.w, canvas_.u(22)};
    std::string summary;
    SDL_Color summaryColor = color::muted;
    if (!panel.selected.empty()) {
        uint64_t bytes = 0;
        for (const auto& row : panel.rows) {
            if (panel.selected.count(row.name) != 0 && !row.directory) bytes += row.size;
        }
        summary = format("%zu selected  %s", panel.selected.size(), formatSize(bytes).c_str());
        summaryColor = color::accent;
    } else {
        size_t folders = 0;
        for (const auto& row : panel.rows) folders += row.directory;
        summary = format("%zu folders  %zu files", folders, panel.rows.size() - folders);
        if (location.inArchive()) {
            summary = std::string(archive::formatName(location.archive->format())) + "  " + summary + "  " +
                      formatSize(location.archive->totalSize());
        } else if (panel.hasSpace) {
            summary += "  " + formatSize(panel.space.free) + " free of " + formatSize(panel.space.total);
        }
    }
    canvas_.label(Font::Small, summary, rect.x + pad, info.y + (info.h - text_.height(Font::Small)) / 2, summaryColor, rect.w - 2 * pad);
    canvas_.hline(rect.x, info.bottom() - 1, rect.w, color::line);

    // The rows. Only visible ones are drawn: a camera folder can hold thousands of files.
    Rect list{rect.x, info.bottom(), rect.w, rect.bottom() - info.bottom()};
    float rowH = kRowHeight * unit_;
    bool parentRow = canGoUp(location);
    size_t count = panel.rows.size() + (parentRow ? 1 : 0);
    float contentH = static_cast<float>(count) * rowH + canvas_.u(24);
    canvas_.scrollArea(list, &panel.scroll, contentH - list.h);
    if (dual_) canvas_.onTap(list, [this, index] { active_ = index; });

    SDL_Rect clip{static_cast<int>(list.x), static_cast<int>(list.y), static_cast<int>(list.w), static_cast<int>(list.h)};
    SDL_SetRenderClipRect(renderer_, &clip);
    size_t first = static_cast<size_t>(std::max(0.0f, panel.scroll / rowH));
    for (size_t i = first; i < count; i++) {
        float y = list.y + static_cast<float>(i) * rowH - panel.scroll;
        if (y > list.bottom()) break;
        Rect rowRect{list.x, y, list.w, rowH};
        if (parentRow && i == 0) {
            Row parent;
            parent.name = "..";
            parent.directory = true;
            drawIcon(parent, {rowRect.x + pad, y + (rowH - canvas_.u(30)) / 2, canvas_.u(30), canvas_.u(30)}, false);
            float textX = rowRect.x + pad + canvas_.u(42);
            canvas_.label(Font::Body, "..", textX, y + canvas_.u(9), color::text);
            canvas_.label(Font::Small, location.inArchive() && location.inner.empty() ? "Leave the archive" : "Parent folder", textX,
                          y + canvas_.u(9) + text_.height(Font::Body) + canvas_.u(2), color::muted);
            canvas_.hline(textX, rowRect.bottom() - 1, rowRect.right() - textX, color::line);
            Rect visible{rowRect.x, std::max(y, list.y), rowRect.w, std::min(rowRect.bottom(), list.bottom()) - std::max(y, list.y)};
            canvas_.onTap(visible, [this, index] {
                active_ = index;
                goUp(panels_[static_cast<size_t>(index)]);
            });
            continue;
        }
        drawRow(index, panel.rows[i - (parentRow ? 1 : 0)], rowRect);
    }
    if (!panel.error.empty() || panel.rows.empty()) {
        float y = list.y + static_cast<float>(parentRow ? 1 : 0) * rowH - panel.scroll + canvas_.u(18);
        if (!panel.error.empty()) canvas_.paragraph(Font::Small, panel.error, list.x + pad, y, list.w - 2 * pad, color::accent);
        else canvas_.label(Font::Small, "Empty folder", list.x + pad, y, color::muted);
    }
    // Scroll bar.
    if (contentH > list.h) {
        float barH = std::max(canvas_.u(24), list.h * list.h / contentH);
        float barY = list.y + (list.h - barH) * (panel.scroll / std::max(1.0f, contentH - list.h));
        canvas_.fill({list.right() - canvas_.u(3), barY, canvas_.u(2), barH}, isActive ? color::faint : color::line);
    }
    SDL_SetRenderClipRect(renderer_, nullptr);
}

void App::drawRow(int index, const Row& row, const Rect& rect) {
    const Panel& panel = panels_[static_cast<size_t>(index)];
    bool selected = panel.selected.count(row.name) != 0;
    float pad = canvas_.u(12);
    if (selected) {
        canvas_.fill(rect, color::accentDark);
        canvas_.fill({rect.x, rect.y, canvas_.u(3), rect.h}, color::accent);
    }
    Rect icon{rect.x + pad, rect.y + (rect.h - canvas_.u(30)) / 2, canvas_.u(30), canvas_.u(30)};
    drawIcon(row, icon, selected);

    float textX = icon.right() + pad, right = rect.right() - pad;
    std::string size;
    if (!row.directory) size = formatSize(row.size);
    float sizeW = size.empty() ? 0 : text_.width(Font::Small, size);
    float nameY = rect.y + canvas_.u(9);
    canvas_.label(Font::Body, row.name, textX, nameY, row.broken ? color::muted : selected ? color::bright : color::text,
                  right - textX - sizeW - canvas_.u(10), Elide::Middle);
    float detailY = nameY + text_.height(Font::Body) + canvas_.u(2);
    if (!size.empty()) canvas_.label(Font::Small, size, right - sizeW, nameY + canvas_.u(2), color::muted);

    std::string detail;
    if (panel.location.inArchive()) {
        if (!row.directory && panel.location.archive->format() == archive::Format::Zip) {
            const archive::Entry& entry = panel.location.archive->entries()[row.entry];
            detail = entry.method == 0 ? "stored" : entry.method == 8 ? "deflate" : format("method %u", entry.method);
            if (entry.size > 0) detail += format(" %3.0f%%", 100.0 * static_cast<double>(entry.packedSize) / static_cast<double>(entry.size));
            if (entry.encrypted) detail += " locked";
            detail += "  ";
        }
        detail += row.mode != 0 ? formatOctal(row.mode) + "  " : "";
        detail += formatTime(row.modified);
    } else {
        detail = formatPermissions(row.mode) + "  " + formatTime(row.modified);
        if (row.symlink) detail += row.broken ? "  broken link" : "  link";
    }
    canvas_.label(Font::Small, detail, textX, detailY, color::muted, right - textX);
    canvas_.hline(textX, rect.bottom() - 1, rect.right() - textX, color::line);

    // Taps: the row opens (or selects while selecting), the icon always selects, a long press opens the menu.
    Row copy = row;
    canvas_.onTap(rect, [this, index, copy] { activate(index, copy); }, [this, index, copy] { itemMenu(index, copy); });
    canvas_.onTap({rect.x, rect.y, icon.right() + pad / 2 - rect.x, rect.h}, [this, index, name = row.name] {
        active_ = index;
        toggle(panels_[static_cast<size_t>(index)], name);
    }, [this, index, copy] { itemMenu(index, copy); });
}

void App::drawIcon(const Row& row, const Rect& rect, bool selected) {
    SDL_Color ink = selected ? color::accent : row.directory ? color::text : color::muted;
    float t = std::max(1.0f, std::round(unit_ * 0.8f));
    if (row.directory) {
        // A folder: a tab and a body.
        Rect body{rect.x, rect.y + rect.h * 0.22f, rect.w, rect.h * 0.66f};
        canvas_.fill({rect.x, rect.y + rect.h * 0.12f, rect.w * 0.42f, rect.h * 0.14f}, ink);
        canvas_.fill(body, selected ? color::accentDark : color::raised);
        canvas_.outline(body, ink, t);
        if (row.name == "..") canvas_.labelIn(body, Font::Small, "..", ink);
    } else {
        // A page with the extension on it; archives and packages get the accent: they open like folders.
        Rect page{rect.x + rect.w * 0.1f, rect.y, rect.w * 0.8f, rect.h};
        canvas_.fill(page, color::background);
        canvas_.outline(page, ink, t);
        canvas_.fill({page.right() - rect.w * 0.22f, page.y, rect.w * 0.22f, rect.w * 0.22f}, ink);  // the folded corner
        bool openable = row.kind == files::Kind::Archive || row.kind == files::Kind::Package;
        canvas_.labelIn({rect.x - canvas_.u(6), page.y + page.h * 0.4f, rect.w + canvas_.u(12), page.h * 0.55f}, Font::Small,
                        row.badge, openable || selected ? color::accent : color::text);
    }
    if (row.symlink) canvas_.fill({rect.right() - canvas_.u(7), rect.bottom() - canvas_.u(7), canvas_.u(7), canvas_.u(7)}, row.broken ? color::faint : color::accent);
}

void App::drawToolbar(const Rect& rect) {
    canvas_.fill(rect, color::surface);
    canvas_.hline(rect.x, rect.y, rect.w, color::line);
    Panel& panel = active();
    bool inArchive = panel.location.inArchive();
    struct Button {
        const char* label;
        std::function<void()> action;
        bool enabled;
        bool highlighted;
    };
    std::vector<Button> buttons;
    if (!panel.selected.empty()) {
        if (inArchive) {
            buttons = {{"Extract \xE2\x86\x92", [this] { copyOrMove(false); }, !other().location.inArchive(), true},
                       {"All", [this] { for (const auto& row : active().rows) active().selected.insert(row.name); }, true, false},
                       {"Clear", [this] { active().selected.clear(); }, true, false},
                       {"Info", [this] { archiveInfo(active()); }, true, false}};
        } else {
            bool toArchive = other().location.inArchive();
            buttons = {{"Copy \xE2\x86\x92", [this] { copyOrMove(false); }, !toArchive, true},
                       {"Move \xE2\x86\x92", [this] { copyOrMove(true); }, !toArchive, false},
                       {"Delete", [this] { deleteSelection(); }, true, false},
                       {"More", [this] { moreMenu(); }, true, false}};
        }
    } else {
        buttons = {{"Places", [this] { placesMenu(); }, true, false},
                   {"New", [this] {
                        showMenu("Create", {{"Folder", [this] { newItem(true); }}, {"Empty file", [this] { newItem(false); }}});
                    }, !inArchive, false},
                   {"Sort", [this] { sortMenu(); }, true, false},
                   {"Select", [this] { for (const auto& row : active().rows) active().selected.insert(row.name); }, !panel.rows.empty(), false},
                   {"More", [this] { moreMenu(); }, true, false}};
    }
    float gap = canvas_.u(6), pad = canvas_.u(8);
    float w = (rect.w - 2 * pad - gap * static_cast<float>(buttons.size() - 1)) / static_cast<float>(buttons.size());
    float x = rect.x + pad;
    for (auto& button : buttons) {
        canvas_.button({x, rect.y + canvas_.u(8), w, rect.h - canvas_.u(16)}, button.label, std::move(button.action),
                       button.highlighted, button.enabled);
        x += w + gap;
    }
}

void App::drawToast() {
    if (toast_.empty() || SDL_GetTicks() >= toastUntil_) return;
    float maxW = std::min(safe_.w - canvas_.u(32), canvas_.u(420)), pad = canvas_.u(12);
    float textH = canvas_.paragraph(Font::Small, toast_, 0, 0, maxW - 2 * pad, color::text, false);
    float textW = std::min(maxW - 2 * pad, text_.width(Font::Small, toast_));
    Rect box{safe_.x + (safe_.w - textW - 2 * pad) / 2, safe_.bottom() - kToolbarHeight * unit_ - textH - 2 * pad - canvas_.u(12),
             textW + 2 * pad, textH + 2 * pad};
    canvas_.fill(box, color::raised);
    canvas_.outline(box, toastError_ ? color::accent : color::line, std::max(1.0f, std::round(unit_ * 0.6f)));
    canvas_.paragraph(Font::Small, toast_, box.x + pad, box.y + pad, textW + 1, toastError_ ? color::accent : color::text);
    canvas_.onTap(box, [this] { toastUntil_ = 0; });
}

void App::toast(std::string message, bool error) {
    if (message.empty()) return;
    SDL_Log("%s", message.c_str());
    toast_ = std::move(message);
    toastError_ = error;
    toastUntil_ = SDL_GetTicks() + (error ? 5000 : 2800);
}

void App::report(const char* verb, const Status& status, const Report& report) {
    std::string items = formatCount(report.done) + (report.done == 1 ? " item" : " items");
    std::string message;
    if (status.wasCancelled()) {
        message = "Cancelled after " + items;
    } else if (!status.ok()) {
        message = status.message();
    } else {
        message = std::string(verb) + " " + items;
        if (report.bytes > 0) message += " (" + formatSize(report.bytes) + ")";
        if (report.skipped > 0) message += ", " + formatCount(report.skipped) + " skipped";
        if (report.failed > 0) message += ", " + formatCount(report.failed) + " failed: " + report.firstError;
    }
    toast(message, !status.ok() || report.failed > 0);
}

void App::runJob(std::string title, Job::Work work, Job::Done done) {
    if (job_) {
        toast("Wait for the current task to finish", true);
        return;
    }
    Uint32 type = wakeEvent_;
    job_ = std::make_unique<Job>(std::move(title), std::move(work), std::move(done), [type] {
        SDL_Event event{};
        event.type = type;
        SDL_PushEvent(&event);  // wakes the event loop; safe from any thread
    });
}

}  // namespace inode
