// Listing, sorting, classifying, copying, moving and deleting with POSIX calls.
#include "fileops.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>

namespace inode::files {

// ---------------------------------------------------------------- paths

std::string join(std::string_view folder, std::string_view name) {
    std::string out(folder);
    if (out.empty() || out.back() != '/') out += '/';
    out += name;
    return out;
}

std::string parentOf(std::string_view path) {
    size_t slash = path.find_last_of('/');
    if (slash == std::string_view::npos) return ".";
    if (slash == 0) return "/";
    return std::string(path.substr(0, slash));
}

std::string_view nameOf(std::string_view path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string extensionOf(std::string_view name) {
    size_t dot = name.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 == name.size()) return {};
    return toLower(name.substr(dot + 1));
}

bool isInside(std::string_view path, std::string_view folder) {
    if (folder == "/") return !path.empty() && path[0] == '/';
    if (path.size() < folder.size() || path.compare(0, folder.size(), folder) != 0) return false;
    return path.size() == folder.size() || path[folder.size()] == '/';
}

Status checkName(std::string_view name) {
    if (name.empty()) return Status::failure("The name is empty");
    if (name == "." || name == "..") return Status::failure("\".\" and \"..\" are reserved names");
    if (name.find('/') != std::string_view::npos) return Status::failure("A name cannot contain '/'");
    if (name.find('\0') != std::string_view::npos) return Status::failure("A name cannot contain NUL");
    if (name.size() > 255) return Status::failure("The name is longer than 255 bytes");
    return Status::success();
}

namespace {

bool exists(const std::string& path) {
    struct stat info;
    return ::lstat(path.c_str(), &info) == 0;
}

}  // namespace

std::string uniqueName(const std::string& folder, std::string_view name) {
    size_t dot = name.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0) dot = name.size();
    // Keep ".tar.gz" together: "backup (2).tar.gz", not "backup.tar (2).gz".
    if (dot > 4 && toLower(name.substr(dot - 4, 4)) == ".tar") dot -= 4;
    std::string_view stem = name.substr(0, dot), extension = name.substr(dot);
    std::string candidate(name);
    for (int number = 2; exists(join(folder, candidate)) && number < 10000; number++) {
        candidate = std::string(stem) + " (" + std::to_string(number) + ")" + std::string(extension);
    }
    return candidate;
}

// ---------------------------------------------------------------- listing

namespace {

void fill(Item& item, const struct stat& info) {
    item.size = static_cast<uint64_t>(info.st_size);
    item.modified = info.st_mtime;
    item.mode = info.st_mode;
    item.owner = info.st_uid;
}

// lstat() first, so links are known as links; then stat() to see what they point at.
Status describe(const std::string& path, Item& item) {
    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) return Status::fromErrno(std::string(nameOf(path)), errno);
    fill(item, info);
    item.directory = S_ISDIR(info.st_mode);
    if (S_ISLNK(info.st_mode)) {
        item.symlink = true;
        struct stat target;
        if (::stat(path.c_str(), &target) == 0) {
            item.directory = S_ISDIR(target.st_mode);
            item.size = static_cast<uint64_t>(target.st_size);
        } else {
            item.broken = true;
        }
    }
    return Status::success();
}

}  // namespace

Status list(const std::string& folder, bool showHidden, std::vector<Item>& out) {
    out.clear();
    std::unique_ptr<DIR, int (*)(DIR*)> dir(::opendir(folder.c_str()), ::closedir);
    if (!dir) return Status::fromErrno("Cannot open " + folder, errno);
    while (dirent* entry = ::readdir(dir.get())) {
        std::string_view name = entry->d_name;
        if (name == "." || name == "..") continue;
        if (!showHidden && name[0] == '.') continue;
        Item item;
        item.name = name;
        if (!describe(join(folder, name), item).ok()) {
            // Gone already, or not even lstat() is allowed: show it with what readdir() knows.
            item.directory = entry->d_type == DT_DIR;
        }
        out.push_back(std::move(item));
    }
    return Status::success();
}

Status stat(const std::string& path, Item& out) {
    out = Item{};
    out.name = nameOf(path);
    return describe(path, out);
}

// ---------------------------------------------------------------- sorting

int naturalCompare(std::string_view a, std::string_view b) {
    size_t i = 0, j = 0;
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            // Compare whole numbers: skip leading zeros, then the longer number is bigger.
            size_t si = i, sj = j;
            while (si < a.size() && a[si] == '0') si++;
            while (sj < b.size() && b[sj] == '0') sj++;
            size_t ei = si, ej = sj;
            while (ei < a.size() && digit(a[ei])) ei++;
            while (ej < b.size() && digit(b[ej])) ej++;
            if (ei - si != ej - sj) return ei - si < ej - sj ? -1 : 1;
            int order = a.substr(si, ei - si).compare(b.substr(sj, ej - sj));
            if (order != 0) return order < 0 ? -1 : 1;
            i = ei;
            j = ej;
            continue;
        }
        char x = lower(a[i]), y = lower(b[j]);
        if (x != y) return static_cast<unsigned char>(x) < static_cast<unsigned char>(y) ? -1 : 1;
        i++;
        j++;
    }
    if (i < a.size()) return 1;
    if (j < b.size()) return -1;
    int order = a.compare(b);  // same ignoring case and zeros: fall back to bytes, so the order is total
    return order < 0 ? -1 : order > 0 ? 1 : 0;
}

void sort(std::vector<Item>& items, SortKey key, bool descending) {
    std::stable_sort(items.begin(), items.end(), [key, descending](const Item& x, const Item& y) {
        if (x.directory != y.directory) return x.directory;
        int order = 0;
        switch (key) {
            case SortKey::Name: break;
            case SortKey::Size: order = x.size < y.size ? -1 : x.size > y.size ? 1 : 0; break;
            case SortKey::Date: order = x.modified < y.modified ? -1 : x.modified > y.modified ? 1 : 0; break;
            case SortKey::Type: order = extensionOf(x.name).compare(extensionOf(y.name)); break;
        }
        if (order == 0) order = naturalCompare(x.name, y.name);
        return descending ? order > 0 : order < 0;
    });
}

// ---------------------------------------------------------------- kinds

Kind kindOf(std::string_view name, bool directory) {
    if (directory) return Kind::Folder;
    static const struct {
        Kind kind;
        const char* extensions;  // separated and surrounded by spaces
    } table[] = {
        {Kind::Image, " png jpg jpeg gif bmp webp svg qoi tga pcx pnm ppm pgm xpm xcf lbm ico heic heif avif tif tiff "},
        {Kind::Package, " apk apks xapk apkm aab "},
        {Kind::Archive, " zip jar aar war ear epub cbz ipa whl nupkg vsix crx xpi docx xlsx pptx odt ods odp tar tgz gz taz tbz bz2 tbz2 xz txz zst lz4 7z rar obb "},
        {Kind::Code, " c h cc cpp cxx hpp hh hxx m mm java kt kts gradle py rb go rs js mjs ts tsx jsx lua sh bash zsh fish pl php cs swift dart sql glsl vert frag cmake mk smali "},
        {Kind::Text, " txt md markdown log ini cfg conf toml yaml yml json xml html htm css csv tsv properties prop rc srt sub nfo diff patch gitignore "},
        {Kind::Audio, " mp3 ogg oga opus wav flac m4a aac mid midi amr wma "},
        {Kind::Video, " mp4 mkv webm 3gp avi mov m4v ts wmv flv "},
        {Kind::Document, " pdf doc xls ppt rtf odg djvu "},
        {Kind::Executable, " so a o elf bin dex odex oat vdex art ko img "},
    };
    std::string extension = extensionOf(name);
    if (extension.empty()) {
        std::string lower = toLower(name);
        if (lower == "makefile" || lower == "dockerfile" || lower == "readme" || lower == "license") return Kind::Text;
        return Kind::Other;
    }
    std::string key = " " + extension + " ";
    for (const auto& row : table) {
        if (std::strstr(row.extensions, key.c_str()) != nullptr) return row.kind;
    }
    return Kind::Other;
}

std::string badgeOf(std::string_view name) {
    std::string extension = extensionOf(name);
    if (extension.empty() || extension.size() > 4) return extension.empty() ? "-" : extension.substr(0, 4);
    for (char& c : extension) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return extension;
}

Kind sniff(const std::string& path) {
    Status status;
    File file = File::openRead(path, status);
    if (!file.isOpen()) return Kind::Other;
    uint8_t b[512];
    long n = file.readAt(0, b, sizeof b);
    if (n <= 0) return Kind::Text;  // empty files open in the text viewer
    auto size = static_cast<size_t>(n);
    auto starts = [&](const char* magic, size_t at = 0) {
        size_t length = std::strlen(magic);
        return size >= at + length && std::memcmp(b + at, magic, length) == 0;
    };
    if (starts("\x89PNG") || starts("\xFF\xD8\xFF") || starts("GIF8") || starts("BM") || starts("qoif") ||
        (starts("RIFF") && starts("WEBP", 8)) || starts("<svg"))
        return Kind::Image;
    if (starts("PK\x03\x04") || starts("PK\x05\x06") || deflate::isGzip(b, size) || starts("ustar", 257)) return Kind::Archive;
    if (starts("\x7F" "ELF") || starts("dex\n")) return Kind::Executable;
    if (starts("%PDF")) return Kind::Document;
    if (starts("ID3") || starts("OggS") || starts("fLaC") || (starts("RIFF") && starts("WAVE", 8))) return Kind::Audio;
    if (starts("ftyp", 4) || starts("\x1A\x45\xDF\xA3")) return Kind::Video;
    // Text: no NUL bytes and valid UTF-8 (the last character may be cut by the 512 bytes).
    if (std::memchr(b, 0, size) != nullptr) return Kind::Other;
    std::string_view text(reinterpret_cast<const char*>(b), size);
    if (size == sizeof b) text = text.substr(0, utf8Start(text, size - 1));
    return isValidUtf8(text) ? Kind::Text : Kind::Other;
}

const char* kindName(Kind kind) {
    switch (kind) {
        case Kind::Folder: return "Folder";
        case Kind::Image: return "Image";
        case Kind::Text: return "Text";
        case Kind::Code: return "Source code";
        case Kind::Archive: return "Archive";
        case Kind::Package: return "Android package";
        case Kind::Audio: return "Audio";
        case Kind::Video: return "Video";
        case Kind::Document: return "Document";
        case Kind::Executable: return "Binary";
        case Kind::Other: break;
    }
    return "File";
}

// ---------------------------------------------------------------- simple changes

Status makeFolder(const std::string& path) {
    if (::mkdir(path.c_str(), 0775) != 0) return Status::fromErrno("Cannot create " + std::string(nameOf(path)), errno);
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

bool spaceOf(const std::string& path, Space& space) {
    struct statvfs info;
    if (::statvfs(path.c_str(), &info) != 0) return false;
    space.total = static_cast<uint64_t>(info.f_blocks) * info.f_frsize;
    space.free = static_cast<uint64_t>(info.f_bavail) * info.f_frsize;
    return true;
}

// ---------------------------------------------------------------- walking trees

namespace {

// Calls `visit(path)` for every entry of a folder; stops at the first failure.
template <typename Visit>
Status forEachChild(const std::string& folder, Visit visit) {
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
        File out = File::create(to, status, info.st_mode & 0777);
        if (!out.isOpen()) {
            report_.fail(status);
            return Status::success();
        }
        for (;;) {
            if (progress_.cancelled()) {
                out = File();
                ::unlink(to.c_str());  // no half-copied file left behind
                return Status::cancelled();
            }
            ssize_t count = ::read(in.fd(), buffer_.data(), buffer_.size());
            if (count < 0 && errno == EINTR) continue;
            if (count < 0 || (count > 0 && !out.writeAll(buffer_.data(), static_cast<size_t>(count)))) {
                int error = errno;
                out = File();
                ::unlink(to.c_str());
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

// ---------------------------------------------------------------- File

File& File::operator=(File&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) ::close(fd_);
        fd_ = other.release();
    }
    return *this;
}

File::~File() {
    if (fd_ >= 0) ::close(fd_);
}

File File::openRead(const std::string& path, Status& status) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    status = fd < 0 ? Status::fromErrno("Cannot open " + std::string(nameOf(path)), errno) : Status::success();
    return File(fd);
}

File File::create(const std::string& path, Status& status, mode_t mode) {
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    status = fd < 0 ? Status::fromErrno("Cannot create " + std::string(nameOf(path)), errno) : Status::success();
    return File(fd);
}

long File::readAt(uint64_t offset, void* buffer, size_t size) const {
    size_t done = 0;
    while (done < size) {
        ssize_t count = ::pread(fd_, static_cast<char*>(buffer) + done, size - done, static_cast<off_t>(offset + done));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return -1;
        if (count == 0) break;
        done += static_cast<size_t>(count);
    }
    return static_cast<long>(done);
}

bool File::writeAll(const void* data, size_t size) {
    size_t done = 0;
    while (done < size) {
        ssize_t count = ::write(fd_, static_cast<const char*>(data) + done, size - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        done += static_cast<size_t>(count);
    }
    return true;
}

uint64_t File::size() const {
    struct stat info;
    return ::fstat(fd_, &info) == 0 ? static_cast<uint64_t>(info.st_size) : 0;
}

long FileSource::read(uint8_t* buffer, size_t capacity) {
    size_t want = static_cast<size_t>(std::min<uint64_t>(capacity, left_));
    if (want == 0) return 0;
    long count = file_.readAt(offset_, buffer, want);
    if (count < 0) {
        error_ = std::string("Read error: ") + std::strerror(errno);
        return -1;
    }
    offset_ += static_cast<uint64_t>(count);
    left_ -= static_cast<uint64_t>(count);
    return count;
}

bool FileSink::write(const uint8_t* data, size_t size) {
    if (!file_.writeAll(data, size)) {
        error = errno;
        return false;
    }
    progress_.addBytes(size);
    return true;
}

}  // namespace inode::files
