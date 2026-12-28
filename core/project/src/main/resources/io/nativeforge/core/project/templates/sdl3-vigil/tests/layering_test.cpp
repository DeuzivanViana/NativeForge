#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <string_view>

#include "check.h"

namespace {

namespace fs = std::filesystem;
using Folders = std::set<std::string>;

// What each layer may include besides itself.
const std::map<std::string, Folders> kAllowed{
    {"base", {}},
    {"security", {"base", "link", "mbedtls", "psa"}},
    {"media", {"base"}},
    {"storage", {"base", "security", "media", "link", "vision"}},
    {"net", {"base", "security", "link", "mbedtls", "arpa", "netinet", "sys", "net"}},
    {"watch", {"base", "storage", "net", "security", "media", "link", "vision", "arpa", "netinet", "sys"}},
    {"panel", {"base", "watch", "storage", "net", "security", "media", "vision"}},
    {"station", {"base", "panel", "watch", "storage", "net", "security"}},
    {"ui", {"base", "station", "watch", "storage", "security", "media", "vision"}},
    {"platform", {"ui", "station", "watch", "security", "media", "SDL3", "SDL3_ttf", "nf", "camera", "media", "android"}},
};
// The code that also runs on the ESP32 knows neither the phone nor Arduino.
const std::map<std::string, Folders> kShared{{"vision", {}}, {"link", {"..", "mbedtls", "psa"}}};

// The folder in `#include "folder/file.h"` or `#include <folder/file.h>`; empty for the standard library.
std::string includedFolder(const std::string& line) {
    constexpr std::string_view kInclude = "#include ";
    if (!line.starts_with(kInclude)) return "";
    const auto slash = line.find('/');
    return slash == std::string::npos ? "" : line.substr(kInclude.size() + 1, slash - kInclude.size() - 1);
}

void checkLayers(const fs::path& root, const std::map<std::string, Folders>& layers) {
    for (const auto& [layer, allowed] : layers) {
        CHECK(fs::is_directory(root / layer));
        for (const auto& entry : fs::directory_iterator(root / layer)) {
            std::ifstream input(entry.path());
            for (std::string line; std::getline(input, line);) {
                const std::string folder = includedFolder(line);
                if (!folder.empty() && folder != layer && !allowed.contains(folder)) check::fail(entry.path().string().c_str(), 0, "may not contain " + line);
                if (line.find("Arduino.h") != std::string::npos) check::fail(entry.path().string().c_str(), 0, "may not contain " + line);
            }
        }
    }
}

}  // namespace

TEST(layersIncludeOnlyTheLayersBelow) {
    const fs::path project = VIGIL_SOURCES;
    checkLayers(project / "src", kAllowed);
    checkLayers(project / "firmware/vigil_esp32/src/shared", kShared);
}
