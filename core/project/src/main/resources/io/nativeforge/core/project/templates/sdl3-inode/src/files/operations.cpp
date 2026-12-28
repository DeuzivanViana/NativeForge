#include "files/operations.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <memory>

#include "base/utf8.h"
#include "files/file.h"
#include "files/listing.h"
#include "files/path.h"

namespace inode::files {

Status makeFolder(const std::string& path) {
    if (::mkdir(path.c_str(), 0775) != 0) return Status::fromErrno("Cannot create " + std::string(nameOf(path)), errno);
    return Status::success();
}

Status makeFolders(const std::string& path) {
    struct stat info;
    if (::stat(path.c_str(), &info) == 0) {
        return S_ISDIR(info.st_mode) ? Status::success() : Status::failure(path + " exists and is not a folder");
    }
    std::string parent = parentOf(path);
    if (parent != path && parent != ".") {
        Status status = makeFolders(parent);
        if (!status.ok()) return status;
    }
    if (::mkdir(path.c_str(), 0775) != 0 && errno != EEXIST) return Status::fromErrno("Cannot create " + path, errno);
    return Status::success();
}

Status makeFile(const std::string& path) {
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0) return Status::fromErrno("Cannot create " + std::string(nameOf(path)), errno);
    ::close(fd);
    return Status::success();
}

Status rename(const std::string& from, const std::string& to) {
    if (from == to) return Status::success();
    // rename() would silently replace an existing file; a rename should not.
    if (exists(to) && toLower(from) != toLower(to)) return Status::failure(std::string(nameOf(to)) + " already exists");
    if (::rename(from.c_str(), to.c_str()) != 0) return Status::fromErrno("Cannot rename " + std::string(nameOf(from)), errno);
    return Status::success();
}

Status saveFile(const std::string& path, std::string_view contents) {
    const std::unique_ptr<char, decltype(&std::free)> resolved(::realpath(path.c_str(), nullptr), std::free);
    const std::string target = resolved ? resolved.get() : path, folder = parentOf(target);
    Item old;
    const bool existed = stat(target, old).ok();
    const std::string draft = join(folder, uniqueName(folder, "." + std::string(nameOf(target)) + ".saving"));
    Status status;
    {
        File file = File::create(draft, status);
        if (!file.isOpen()) return status;
        if (!file.writeAll(contents.data(), contents.size())) status = Status::fromErrno("Cannot save " + std::string(nameOf(path)), errno);
        // Best effort: shared storage has no permissions of its own.
        if (existed && ::fchmod(file.fd(), static_cast<mode_t>(old.mode & 07777)) != 0) errno = 0;
    }
    if (status.ok() && ::rename(draft.c_str(), target.c_str()) != 0) status = Status::fromErrno("Cannot save " + std::string(nameOf(path)), errno);
    if (!status.ok()) ::unlink(draft.c_str());
    return status;
}

// ---------------------------------------------------------------- walking trees

Status forEachChild(const std::string& folder, const std::function<Status(const std::string&)>& visit) {
    std::unique_ptr<DIR, int (*)(DIR*)> dir(::opendir(folder.c_str()), ::closedir);
    if (!dir) return Status::fromErrno("Cannot open " + folder, errno);
    std::vector<std::string> names;  // read first: changing a folder while reading it is undefined
    while (dirent* entry = ::readdir(dir.get())) {
        std::string_view name = entry->d_name;
        if (name != "." && name != "..") names.emplace_back(name);
    }
    dir.reset();
    for (const auto& name : names) {
        Status status = visit(join(folder, name));
        if (!status.ok()) return status;
    }
    return Status::success();
}

namespace {

Status measureOne(const std::string& path, Totals& totals, Progress& progress) {
    if (progress.cancelled()) return Status::cancelled();
    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) return Status::fromErrno(std::string(nameOf(path)), errno);
    if (S_ISLNK(info.st_mode)) {
        totals.links++;
    } else if (S_ISDIR(info.st_mode)) {
        totals.folders++;
        progress.setCurrent(nameOf(path));
        // Unreadable subfolders are counted but not entered.
        (void)forEachChild(path, [&](const std::string& child) { return measureOne(child, totals, progress); });
        if (progress.cancelled()) return Status::cancelled();
    } else {
        totals.files++;
        totals.bytes += static_cast<uint64_t>(info.st_size);
    }
    return Status::success();
}

}  // namespace

Status measure(const std::vector<std::string>& paths, Totals& totals, Progress& progress) {
    totals = Totals{};
    for (const auto& path : paths) {
        Status status = measureOne(path, totals, progress);
        if (!status.ok()) return status;
    }
    return Status::success();
}

std::vector<std::string> conflicts(const std::vector<std::string>& sources, const std::string& destination) {
    std::vector<std::string> out;
    for (const auto& source : sources) {
        std::string target = join(destination, nameOf(source));
        if (target != source && exists(target)) out.emplace_back(nameOf(source));
    }
    return out;
}

// ---------------------------------------------------------------- copy, move, delete

namespace {

constexpr std::string_view kPartName = ".inode-part";

class Copier {
public:
    Copier(Progress& progress, Report& report) : progress_(progress), report_(report), buffer_(1 << 20) {}

    // Copies `from` (file, folder or link) to the path `to`, merging into an existing folder.
    Status copy(const std::string& from, const std::string& to) {
        if (progress_.cancelled()) return Status::cancelled();
        struct stat info;
        if (::lstat(from.c_str(), &info) != 0) return Status::fromErrno(std::string(nameOf(from)), errno);
        progress_.setCurrent(nameOf(from));
        if (S_ISLNK(info.st_mode)) return copyLink(from, to);
        if (S_ISDIR(info.st_mode)) return copyFolder(from, to, info);
        if (S_ISREG(info.st_mode)) return copyFile(from, to, info);
        report_.skipped++;  // devices, pipes and sockets have no contents to copy
        return Status::success();
    }

private:
    Status copyLink(const std::string& from, const std::string& to) {
        char target[4096];
        ssize_t length = ::readlink(from.c_str(), target, sizeof target - 1);
        if (length < 0) return Status::fromErrno(std::string(nameOf(from)), errno);
        target[length] = '\0';
        ::unlink(to.c_str());
        if (::symlink(target, to.c_str()) != 0) {
            // Shared storage (FUSE) has no symbolic links: note it and go on.
            report_.fail(Status::fromErrno("Link " + std::string(nameOf(from)), errno));
            return Status::success();
        }
        report_.done++;
        progress_.addItem();
        return Status::success();
    }

    Status copyFolder(const std::string& from, const std::string& to, const struct stat& info) {
        if (::mkdir(to.c_str(), (info.st_mode & 07777) | S_IRWXU) != 0 && errno != EEXIST) {
            report_.fail(Status::fromErrno("Cannot create " + to, errno));
            return Status::success();
        }
        Status status = forEachChild(from, [&](const std::string& child) { return copy(child, join(to, nameOf(child))); });
        if (status.wasCancelled()) return status;
        if (!status.ok()) report_.fail(status);
        struct timespec times[2] = {info.st_atim, info.st_mtim};
        ::utimensat(AT_FDCWD, to.c_str(), times, 0);
        report_.done++;
        progress_.addItem();
        return Status::success();
    }

    Status copyFile(const std::string& from, const std::string& to, const struct stat& info) {
        Status status;
        File in = File::openRead(from, status);
        if (!in.isOpen()) {
            report_.fail(status);
            return Status::success();
        }
        // Written next to the destination and renamed at the end, so a file being replaced survives a failed copy.
        std::string part = join(parentOf(to), kPartName);
        File out = File::create(part, status, info.st_mode & 0777);
        if (!out.isOpen()) {
            report_.fail(status);
            return Status::success();
        }
        for (;;) {
            if (progress_.cancelled()) {
                out = File();
                ::unlink(part.c_str());  // no half-copied file left behind
                return Status::cancelled();
            }
            ssize_t count = ::read(in.fd(), buffer_.data(), buffer_.size());
            if (count < 0 && errno == EINTR) continue;
            if (count < 0 || (count > 0 && !out.writeAll(buffer_.data(), static_cast<size_t>(count)))) {
                int error = errno;
                out = File();
                ::unlink(part.c_str());
                report_.fail(Status::fromErrno(count < 0 ? "Read " + std::string(nameOf(from)) : "Write " + to, error));
                return Status::success();
            }
            if (count == 0) break;
            progress_.addBytes(static_cast<uint64_t>(count));
            report_.bytes += static_cast<uint64_t>(count);
        }
        ::fchmod(out.fd(), info.st_mode & 07777);  // may be refused on shared storage; harmless
        struct timespec times[2] = {info.st_atim, info.st_mtim};
        ::futimens(out.fd(), times);
        out = File();
        if (::rename(part.c_str(), to.c_str()) != 0) {
            report_.fail(Status::fromErrno("Write " + to, errno));
            ::unlink(part.c_str());
            return Status::success();
        }
        report_.done++;
        progress_.addItem();
        return Status::success();
    }

    Progress& progress_;
    Report& report_;
    std::vector<char> buffer_;
};

Status removeTree(const std::string& path, Progress& progress, Report& report) {
    if (progress.cancelled()) return Status::cancelled();
    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) {
        if (errno != ENOENT) report.fail(Status::fromErrno(std::string(nameOf(path)), errno));
        return Status::success();
    }
    progress.setCurrent(nameOf(path));
    if (S_ISDIR(info.st_mode)) {
        Status status = forEachChild(path, [&](const std::string& child) { return removeTree(child, progress, report); });
        if (status.wasCancelled()) return status;
        if (!status.ok()) report.fail(status);
        if (::rmdir(path.c_str()) != 0) {
            report.fail(Status::fromErrno("Cannot delete " + std::string(nameOf(path)), errno));
            return Status::success();
        }
    } else {
        if (::unlink(path.c_str()) != 0) {
            report.fail(Status::fromErrno("Cannot delete " + std::string(nameOf(path)), errno));
            return Status::success();
        }
        progress.addBytes(static_cast<uint64_t>(info.st_size));
    }
    report.done++;
    progress.addItem();
    return Status::success();
}

bool isFolder(const std::string& path) {
    struct stat info;
    return ::lstat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

// Where `source` goes in `destination`, or "" to skip it. Applies the conflict choice.
std::string targetFor(const std::string& source, const std::string& destination, Conflict conflict, Report& report) {
    std::string target = join(destination, nameOf(source));
    if (target == source) return join(destination, uniqueName(destination, nameOf(source)));  // a copy next to itself
    if (!exists(target)) return target;
    switch (conflict) {
        case Conflict::Skip: report.skipped++; return {};
        case Conflict::KeepBoth: return join(destination, uniqueName(destination, nameOf(source)));
        case Conflict::Overwrite: return target;
    }
    return target;
}

void setTotals(const std::vector<std::string>& paths, Progress& progress, bool countBytes) {
    Totals totals;
    if (measure(paths, totals, progress).ok()) {
        progress.setTotals(countBytes ? totals.bytes : 0, totals.files + totals.folders + totals.links);
    }
}

}  // namespace

Status copy(const std::vector<std::string>& sources, const std::string& destination, Conflict conflict,
            Progress& progress, Report& report) {
    setTotals(sources, progress, true);
    Copier copier(progress, report);
    for (const auto& source : sources) {
        if (isInside(destination, source)) {
            report.fail(Status::failure("Cannot copy " + std::string(nameOf(source)) + " into itself"));
            continue;
        }
        std::string target = targetFor(source, destination, conflict, report);
        if (target.empty()) continue;
        // Overwriting a file with a folder or a folder with a file: remove the old one first.
        if (exists(target) && isFolder(target) != isFolder(source)) {
            Report ignored;
            (void)removeTree(target, progress, ignored);
        }
        Status status = copier.copy(source, target);
        if (!status.ok()) return status;
    }
    return Status::success();
}

Status copyAs(const std::string& source, const std::string& target, Progress& progress, Report& report) {
    return Copier(progress, report).copy(source, target);
}

Status move(const std::vector<std::string>& sources, const std::string& destination, Conflict conflict,
            Progress& progress, Report& report) {
    progress.setTotals(0, sources.size());
    for (const auto& source : sources) {
        if (progress.cancelled()) return Status::cancelled();
        if (parentOf(source) == destination) {
            report.skipped++;  // already there
            continue;
        }
        if (isInside(destination, source)) {
            report.fail(Status::failure("Cannot move " + std::string(nameOf(source)) + " into itself"));
            continue;
        }
        std::string target = targetFor(source, destination, conflict, report);
        if (target.empty()) continue;
        progress.setCurrent(nameOf(source));
        bool targetExists = exists(target);
        bool merge = targetExists && isFolder(target) && isFolder(source);
        if (targetExists && !merge) {
            Report ignored;
            (void)removeTree(target, progress, ignored);
        }
        if (!merge && ::rename(source.c_str(), target.c_str()) == 0) {
            report.done++;
            progress.addItem();
            continue;
        }
        if (!merge && errno != EXDEV) {
            report.fail(Status::fromErrno("Cannot move " + std::string(nameOf(source)), errno));
            continue;
        }
        // Another file system (internal storage to an SD card), or a folder merge: copy, then
        // delete the original only if every file arrived.
        Report copied;
        Copier copier(progress, copied);
        Status status = copier.copy(source, target);
        report.bytes += copied.bytes;
        if (!status.ok()) return status;
        if (copied.failed > 0) {
            report.failed += copied.failed;
            if (report.firstError.empty()) report.firstError = copied.firstError;
            continue;
        }
        Report removed;
        status = removeTree(source, progress, removed);
        if (!status.ok()) return status;
        report.done++;
    }
    return Status::success();
}

Status remove(const std::vector<std::string>& paths, Progress& progress, Report& report) {
    setTotals(paths, progress, false);
    for (const auto& path : paths) {
        Status status = removeTree(path, progress, report);
        if (!status.ok()) return status;
    }
    return Status::success();
}

}  // namespace inode::files
