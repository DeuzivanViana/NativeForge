#include "files/recycle_bin.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <ctime>

#include "files/file.h"
#include "files/listing.h"
#include "files/operations.h"
#include "files/path.h"

namespace inode::files {
namespace {

constexpr const char* kBin = ".inode-bin";
constexpr const char* kNoMedia = ".nomedia";  // keeps deleted pictures out of Android's gallery
constexpr size_t kLongestPath = 16 * 1024;

std::string binOf(const std::string& volume) { return join(volume, kBin); }
std::string filesOf(const std::string& bin) { return join(bin, "files"); }
std::string infoOf(const std::string& bin) { return join(bin, "info"); }

// The info file of an item: <bin>/files/<id> to <bin>/info/<id>.
std::string infoFileOf(const std::string& stored) { return join(infoOf(parentOf(parentOf(stored))), nameOf(stored)); }

Status writeText(const std::string& path, const std::string& text) {
    Status status;
    File file = File::create(path, status);
    if (file.isOpen() && !file.writeAll(text.data(), text.size())) status = Status::fromErrno("Write " + path, errno);
    return status;
}

std::string readText(const std::string& path) {
    Status status;
    const File file = File::openRead(path, status);
    if (!file.isOpen()) return {};
    std::string text(kLongestPath, '\0');
    text.resize(static_cast<size_t>(std::max(0L, file.readAt(0, text.data(), text.size()))));
    return text;
}

Status prepare(const std::string& bin) {
    for (const std::string& folder : {filesOf(bin), infoOf(bin)}) {
        if (Status status = makeFolders(folder); !status.ok()) return status;
    }
    (void)makeFile(join(bin, kNoMedia));  // there already after the first time
    return Status::success();
}

// The name something has in the bin. The time makes it unique across runs, the name keeps the extension.
std::string idFor(const std::string& files, const std::string& path) {
    constexpr size_t kLongestName = 200;
    std::string_view name = nameOf(path);
    const std::string id = std::to_string(std::time(nullptr)) + "-";
    if (name.size() > kLongestName) name.remove_prefix(name.size() - kLongestName);
    return uniqueName(files, id + std::string(name));
}

template <typename Action>
Status forEach(const std::vector<std::string>& paths, Progress& progress, Report& report, Action action) {
    progress.setTotals(0, paths.size());
    for (const std::string& path : paths) {
        if (progress.cancelled()) return Status::cancelled();
        progress.setCurrent(nameOf(path));
        if (const Status status = action(path); status.ok()) report.done++;
        else report.fail(status);
        progress.addItem();
    }
    return Status::success();
}

}  // namespace

std::optional<std::string> RecycleBin::volumeOf(const std::string& path) const {
    for (const std::string& volume : volumes_) {
        if (path != volume && isInside(path, volume)) return volume;
    }
    return std::nullopt;
}

bool RecycleBin::accepts(const std::string& path) const {
    const auto volume = volumeOf(path);
    // Neither what is in the bin nor a folder that holds the bin.
    return volume && !isInside(path, binOf(*volume)) && !isInside(binOf(*volume), path);
}

Status RecycleBin::put(const std::vector<std::string>& paths, Progress& progress, Report& report) const {
    return forEach(paths, progress, report, [this](const std::string& path) {
        return accepts(path) ? putOne(path, *volumeOf(path)) : Status::failure(std::string(nameOf(path)) + " cannot go to the recycle bin");
    });
}

Status RecycleBin::putOne(const std::string& path, const std::string& volume) const {
    const std::string bin = binOf(volume);
    if (Status status = prepare(bin); !status.ok()) return status;
    const std::string stored = join(filesOf(bin), idFor(filesOf(bin), path));
    // The note goes first: an item without one could not find its way back.
    if (Status status = writeText(infoFileOf(stored), path); !status.ok()) return status;
    if (::rename(path.c_str(), stored.c_str()) == 0) return Status::success();
    const Status status = Status::fromErrno("Cannot recycle " + std::string(nameOf(path)), errno);
    ::unlink(infoFileOf(stored).c_str());
    return status;
}

std::vector<RecycleBin::Item> RecycleBin::items() const {
    std::vector<Item> out;
    for (const std::string& volume : volumes_) {
        const std::string folder = filesOf(binOf(volume));
        std::vector<files::Item> stored;
        if (!list(folder, true, stored).ok()) continue;  // nothing was deleted here yet
        for (const files::Item& item : stored) {
            Item entry;
            entry.stored = join(folder, item.name);
            entry.original = readText(infoFileOf(entry.stored));
            if (entry.original.empty()) entry.original = join(volume, item.name);
            struct stat info;
            entry.deleted = ::stat(infoFileOf(entry.stored).c_str(), &info) == 0 ? info.st_mtime : item.modified;
            out.push_back(std::move(entry));
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Item& a, const Item& b) { return a.deleted > b.deleted; });
    return out;
}

Status RecycleBin::restore(const std::vector<std::string>& stored, Progress& progress, Report& report) const {
    return forEach(stored, progress, report, [this](const std::string& path) { return restoreOne(path); });
}

Status RecycleBin::restoreOne(const std::string& stored) const {
    std::string original = readText(infoFileOf(stored));
    if (original.empty()) original = join(volumeOf(stored).value_or("/"), nameOf(stored));
    const std::string folder = parentOf(original);
    if (Status status = makeFolders(folder); !status.ok()) return status;
    const std::string target = join(folder, uniqueName(folder, nameOf(original)));
    if (::rename(stored.c_str(), target.c_str()) != 0) return Status::fromErrno("Cannot restore " + std::string(nameOf(original)), errno);
    ::unlink(infoFileOf(stored).c_str());
    return Status::success();
}

Status RecycleBin::erase(const std::vector<std::string>& stored, Progress& progress, Report& report) const {
    const Status status = remove(stored, progress, report);
    for (const std::string& path : stored) {
        if (!exists(path)) ::unlink(infoFileOf(path).c_str());
    }
    return status;
}

}  // namespace inode::files
