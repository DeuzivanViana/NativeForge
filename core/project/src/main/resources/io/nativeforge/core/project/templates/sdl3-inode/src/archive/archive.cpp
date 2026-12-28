// What every archive format shares: the folder tree and safe extraction.
#include "archive/archive.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>

#include "base/format.h"
#include "files/file.h"
#include "files/path.h"

namespace inode::archive {

const char* formatName(Format format) {
    switch (format) {
        case Format::Zip: return "ZIP";
        case Format::Tar: return "tar";
        case Format::TarGzip: return "tar.gz";
        case Format::Gzip: return "gzip";
    }
    return "?";
}

std::string_view Entry::name() const {
    std::string_view view = path;
    size_t slash = view.find_last_of('/');
    return slash == std::string_view::npos ? view : view.substr(slash + 1);
}

bool cleanPath(std::string& path) {
    std::replace(path.begin(), path.end(), '\\', '/');  // written by some Windows tools
    std::string out;
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find('/', start);
        if (end == std::string::npos) end = path.size();
        std::string_view part(path.data() + start, end - start);
        if (part == "..") return false;
        if (!part.empty() && part != ".") {
            if (!out.empty()) out += '/';
            out += part;
        }
        start = end + 1;
    }
    path = std::move(out);
    return !path.empty();
}

// ---------------------------------------------------------------- the tree

void Archive::finish() {
    std::vector<Entry> kept;
    kept.reserve(entries_.size());
    size_t unsafe = 0;
    byPath_.clear();
    for (auto& entry : entries_) {
        if (!cleanPath(entry.path)) {
            unsafe++;
            continue;
        }
        // A path that appears twice (a tar with an updated file): the later entry wins.
        auto [it, added] = byPath_.emplace(entry.path, kept.size());
        if (added) kept.push_back(std::move(entry));
        else kept[it->second] = std::move(entry);
    }
    entries_ = std::move(kept);

    // Folders that only appear in paths ("a/b/c.txt" without "a/" and "a/b/") get entries.
    size_t original = entries_.size();
    for (size_t i = 0; i < original; i++) {
        std::string parent = entries_[i].path;
        for (size_t slash = parent.find_last_of('/'); slash != std::string::npos; slash = parent.find_last_of('/')) {
            parent.resize(slash);
            if (byPath_.count(parent) != 0) break;
            Entry folder;
            folder.path = parent;
            folder.directory = true;
            folder.implicit = true;
            byPath_.emplace(parent, entries_.size());
            entries_.push_back(std::move(folder));
        }
    }

    children_.clear();
    totalSize_ = totalPacked_ = 0;
    for (size_t i = 0; i < entries_.size(); i++) {
        const Entry& entry = entries_[i];
        size_t slash = entry.path.find_last_of('/');
        children_[slash == std::string::npos ? std::string() : entry.path.substr(0, slash)].push_back(i);
        if (!entry.directory) {
            totalSize_ += entry.size;
            totalPacked_ += entry.packedSize;
        }
    }
    if (unsafe > 0) notes_.push_back(inode::format("%zu entries with \"..\" in their path were left out", unsafe));
}

const std::vector<size_t>& Archive::children(const std::string& folder) const {
    static const std::vector<size_t> none;
    auto it = children_.find(folder);
    return it == children_.end() ? none : it->second;
}

const Entry* Archive::find(const std::string& path) const {
    auto it = byPath_.find(path);
    return it == byPath_.end() ? nullptr : &entries_[it->second];
}

std::vector<size_t> Archive::collect(const std::string& path) const {
    std::vector<size_t> out;
    const Entry* entry = find(path);
    if (entry == nullptr) return out;
    out.push_back(static_cast<size_t>(entry - entries_.data()));
    if (!entry->directory) return out;
    std::string prefix = path + "/";
    for (size_t i = 0; i < entries_.size(); i++) {
        if (entries_[i].path.compare(0, prefix.size(), prefix) == 0) out.push_back(i);
    }
    return out;
}

// ---------------------------------------------------------------- extraction

Status Archive::extractFile(const Entry& entry, const std::string& target, Progress& progress) const {
    if (entry.encrypted) return Status::failure(std::string(entry.name()) + " is encrypted (password-protected ZIP entries are not supported)");
    Status status;
    // Owner read and write always: an archive saying 0000 should not give an unusable file.
    mode_t mode = entry.mode != 0 ? static_cast<mode_t>((entry.mode & 0777) | 0600) : 0644;
    files::File out = files::File::create(target, status, mode);
    if (!out.isOpen()) return status;
    files::FileSink sink(out, progress);
    status = read(entry, sink, progress);
    if (status.ok() && sink.error != 0) status = Status::fromErrno("Write " + target, sink.error);
    if (!status.ok()) {
        out = files::File();
        ::unlink(target.c_str());
        return status;
    }
    if (entry.modified > 0) out.setModified(entry.modified);
    return Status::success();
}

Status Archive::extract(const std::vector<size_t>& which, const std::string& base, const std::string& destination,
                        files::Conflict conflict, Progress& progress, Report& report) const {
    // Everything to extract, folders before what they contain (a parent path sorts first).
    std::vector<bool> chosen(entries_.size(), false);
    std::vector<size_t> all;
    for (size_t index : which) {
        if (index >= entries_.size()) continue;
        for (size_t i : collect(entries_[index].path)) {
            if (!chosen[i]) {
                chosen[i] = true;
                all.push_back(i);
            }
        }
    }
    std::sort(all.begin(), all.end(), [this](size_t a, size_t b) { return entries_[a].path < entries_[b].path; });

    uint64_t bytes = 0;
    for (size_t i : all) bytes += entries_[i].directory ? 0 : entries_[i].size;
    progress.setTotals(bytes, all.size());

    std::string prefix = base.empty() ? std::string() : base + "/";
    std::vector<Target> targets;
    for (size_t i : all) {
        if (progress.cancelled()) return Status::cancelled();
        const Entry& entry = entries_[i];
        // The part of the path below the folder on screen; cleanPath() already removed "..".
        std::string relative = entry.path.compare(0, prefix.size(), prefix) == 0 ? entry.path.substr(prefix.size())
                                                                                  : std::string(entry.name());
        std::string target = files::join(destination, relative);
        if (entry.symlink) {
            report.skipped++;  // a link could point anywhere on the phone: never created
            progress.addItem();
            continue;
        }
        if (entry.directory) {
            Status status = files::makeFolders(target);
            if (!status.ok()) report.fail(status);
            else report.done++;
            progress.addItem();
            continue;
        }
        Status status = files::makeFolders(files::parentOf(target));
        if (!status.ok()) {
            report.fail(status);
            continue;
        }
        if (files::exists(target)) {
            if (conflict == files::Conflict::Skip) {
                report.skipped++;
                progress.addItem();
                progress.addBytes(entry.size);
                continue;
            }
            if (conflict == files::Conflict::KeepBoth) {
                std::string folder = files::parentOf(target);
                target = files::join(folder, files::uniqueName(folder, files::nameOf(target)));
            }
        }
        targets.push_back({i, std::move(target)});
    }
    return extractFiles(targets, progress, report);
}

Status Archive::extractFiles(const std::vector<Target>& targets, Progress& progress, Report& report) const {
    for (const auto& target : targets) {
        const Entry& entry = entries_[target.index];
        progress.setCurrent(entry.name());
        Status status = extractFile(entry, target.path, progress);
        if (status.wasCancelled()) return status;
        if (status.ok()) {
            report.done++;
            report.bytes += entry.size;
        } else {
            report.fail(status);
        }
        progress.addItem();
    }
    return Status::success();
}

}  // namespace inode::archive
