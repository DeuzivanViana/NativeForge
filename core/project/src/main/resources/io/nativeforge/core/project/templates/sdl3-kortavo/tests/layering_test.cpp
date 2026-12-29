#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <string_view>

#include "check.h"

namespace {

namespace fs = std::filesystem;

// The folders whose headers each layer may include. Only platform/ may use SDL and the system,
// and only gl/ and platform/ OpenGL.
const std::map<std::string, std::set<std::string>> kAllowed{
    {"base", {"base", "sys"}},
    {"timeline", {"timeline", "base"}},
    {"edit", {"edit", "timeline", "base"}},
    {"captions", {"captions", "edit", "timeline", "base"}},
    {"speech", {"speech", "captions", "timeline", "base"}},
    {"media", {"media", "timeline", "base"}},
    {"audio", {"audio", "media", "timeline", "base"}},
    {"render", {"render", "media", "captions", "timeline", "base"}},
    {"storage", {"storage", "timeline", "base", "nlohmann"}},
    {"engine", {"engine", "audio", "render", "captions", "media", "timeline", "base"}},
    {"gl", {"gl", "render", "media", "timeline", "base", "GLES3", "GLES2", "EGL", "android"}},
    {"studio", {"studio", "engine", "storage", "audio", "render", "captions", "media", "edit", "timeline", "base"}},
    {"ui", {"ui", "studio", "engine", "storage", "audio", "render", "captions", "media", "edit", "timeline", "base"}},
    {"platform", {"platform", "ui", "studio", "gl", "engine", "storage", "audio", "render", "media", "captions", "timeline", "base", "SDL3", "SDL3_image", "SDL3_ttf", "nf", "GLES3", "EGL", "android", "sys"}},
};

// The folder in `#include "folder/file.h"` or `#include <folder/file.h>`; empty when there is none.
std::string includedFolder(std::string_view line) {
    constexpr std::string_view kInclude = "#include ";
    if (!line.starts_with(kInclude)) return {};
    line.remove_prefix(kInclude.size() + 1);
    const size_t slash = line.find('/');
    return slash == std::string_view::npos ? std::string() : std::string(line.substr(0, slash));
}

}  // namespace

TEST(layers_only_include_what_they_may) {
    int files = 0;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(KORTAVO_SOURCES)) {
        const std::string layer = entry.path().parent_path().filename().string();
        if (!entry.is_regular_file() || layer == "src") continue;  // main.cpp knows everything
        const auto allowed = kAllowed.find(layer);
        if (allowed == kAllowed.end()) {
            check::fail(__FILE__, __LINE__, "src/" + layer + " is no layer: add it here");
            continue;
        }
        files++;
        std::ifstream file(entry.path());
        for (std::string line; std::getline(file, line);) {
            const std::string folder = includedFolder(line);
            if (!folder.empty() && !allowed->second.contains(folder)) check::fail(__FILE__, __LINE__, entry.path().string() + ": " + line);
        }
    }
    CHECK(files > 0);
}
