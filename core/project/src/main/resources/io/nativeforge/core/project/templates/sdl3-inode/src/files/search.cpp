#include "files/search.h"

#include <sys/stat.h>

#include <algorithm>
#include <cerrno>

#include "base/utf8.h"
#include "files/file.h"
#include "files/listing.h"
#include "files/path.h"

namespace inode::files {
namespace {

constexpr size_t kPiece = 128 * 1024;

class Searcher {
public:
    Searcher(const Query& query, std::vector<std::string>& found, Progress& progress)
        : query_(query), name_(folded(query.name)), contents_(folded(query.contents)), found_(found), progress_(progress) {
        isPattern_ = name_.find_first_of("*?") != std::string::npos;
    }

    Status visit(const std::string& folder) {
        std::vector<Item> items;
        if (Status status = list(folder, query_.hidden, items); !status.ok()) return status;
        progress_.setCurrent(folder);
        for (const Item& item : items) {
            if (progress_.cancelled()) return Status::cancelled();
            if (found_.size() >= kMostResults) break;
            const std::string path = join(folder, item.name);
            if (matches(item, path)) {
                found_.push_back(path);
                progress_.addItem();
            }
            // A subfolder that cannot be read does not end the search.
            const bool enter = query_.subfolders && item.directory && !item.symlink;
            if (enter && visit(path).wasCancelled()) return Status::cancelled();
        }
        return Status::success();
    }

private:
    std::string folded(std::string_view text) const { return query_.matchCase ? std::string(text) : toLower(text); }

    bool matches(const Item& item, const std::string& path) {
        if (!matchesName(folded(item.name))) return false;
        if (contents_.empty()) return true;
        // Opening a pipe or a device could wait forever.
        return !item.directory && !item.symlink && S_ISREG(item.mode) && fileContains(path);
    }

    bool matchesName(const std::string& name) const {
        return isPattern_ ? matchesPattern(name, name_) : name.find(name_) != std::string::npos;
    }

    bool fileContains(const std::string& path) {
        Status status;
        const File file = File::openRead(path, status);
        if (!file.isOpen()) return false;
        std::string text;  // the end of the previous piece, in case the match crosses it, and the current one
        std::string piece(kPiece, '\0');
        for (uint64_t offset = 0; !progress_.cancelled();) {
            const long count = file.readAt(offset, piece.data(), piece.size());
            if (count <= 0) return false;
            offset += static_cast<uint64_t>(count);
            text += folded(std::string_view(piece).substr(0, static_cast<size_t>(count)));
            if (text.find(contents_) != std::string::npos) return true;
            text.erase(0, text.size() - std::min(text.size(), contents_.size() - 1));
        }
        return false;
    }

    const Query& query_;
    const std::string name_, contents_;
    std::vector<std::string>& found_;
    Progress& progress_;
    bool isPattern_ = false;
};

}  // namespace

Status search(const std::string& folder, const Query& query, std::vector<std::string>& found, Progress& progress) {
    found.clear();
    return Searcher(query, found, progress).visit(folder);
}

bool matchesPattern(std::string_view name, std::string_view pattern) {
    size_t n = 0, p = 0;
    size_t star = std::string_view::npos, resumeAt = 0;
    while (n < name.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            resumeAt = n;
        } else if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == name[n])) {
            const bool wholeCharacter = pattern[p] == '?';
            p++;
            n++;
            while (wholeCharacter && n < name.size() && (static_cast<unsigned char>(name[n]) & 0xC0) == 0x80) n++;
        } else if (star != std::string_view::npos) {
            p = star + 1;  // let the last * take one more byte
            n = ++resumeAt;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') p++;
    return p == pattern.size();
}

}  // namespace inode::files
