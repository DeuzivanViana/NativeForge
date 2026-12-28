#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <string_view>

#include "check.h"

namespace {

namespace fs = std::filesystem;

// The folders whose headers each layer may include. platform/ is the only one that may use SDL and Android.
const std::map<std::string, std::set<std::string>> kAllowed{
    {"base", {"base"}},
    {"codec", {"codec", "base"}},
    {"files", {"files", "codec", "base"}},
    {"archive", {"archive", "files", "codec", "base"}},
    {"browser", {"browser", "archive", "files", "codec", "base"}},
    {"ui", {"ui", "browser", "files", "base"}},
    {"viewers", {"viewers", "ui", "browser", "files", "base"}},
    {"actions", {"actions", "ui", "browser", "archive", "files", "base"}},
    {"platform", {"platform", "ui", "browser", "files", "base", "SDL3", "SDL3_image", "SDL3_ttf", "nf"}},
};

// The folder in `#include "folder/file.h"` or `#include <folder/file.h>`; empty for the standard library and POSIX.
std::string includedFolder(const std::string& line) {
    constexpr std::string_view kInclude = "#include ";
    if (!line.starts_with(kInclude)) return "";
    const auto slash = line.find('/');
    if (slash == std::string::npos || line.starts_with("#include <sys/")) return "";
    return line.substr(kInclude.size() + 1, slash - kInclude.size() - 1);
}

void checkFile(const fs::path& file, const std::set<std::string>& allowed) {
    std::ifstream input(file);
    for (std::string line; std::getline(input, line);) {
        const std::string folder = includedFolder(line);
        if (!folder.empty() && !allowed.contains(folder)) check::fail(file.string().c_str(), 0, "may not contain " + line);
    }
}

}  // namespace

TEST(layersIncludeOnlyTheLayersBelow) {
    for (const auto& [layer, allowed] : kAllowed) {
        const fs::path folder = fs::path(INODE_SOURCES) / layer;
        CHECK(fs::is_directory(folder));
        for (const auto& entry : fs::directory_iterator(folder)) checkFile(entry.path(), allowed);
    }
}
