#include "base/files.h"

#include <filesystem>
#include <fstream>
#include <iterator>

namespace kortavo::files {

namespace fs = std::filesystem;

bool exists(const std::string& path) {
    std::error_code error;
    return !path.empty() && std::filesystem::is_regular_file(path, error);
}

std::optional<std::string> read(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(file), {});
}

Status write(const std::string& path, std::string_view contents) {
    const std::string partial = path + ".part";
    {
        std::ofstream file(partial, std::ios::binary | std::ios::trunc);
        file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        file.close();
        if (!file) return Status::failure("Could not write " + nameOf(path) + ": the storage may be full");
    }
    std::error_code error;
    fs::rename(partial, path, error);
    if (error) return Status::failure("Could not write " + nameOf(path) + ": " + error.message());
    return Status::success();
}

std::string join(const std::string& folder, std::string_view name) { return (fs::path(folder) / name).string(); }

std::string nameOf(const std::string& path) { return fs::path(path).filename().string(); }

std::string stemOf(const std::string& path) { return fs::path(path).stem().string(); }

std::string freePath(const std::string& folder, const std::string& name) {
    const fs::path wanted(name);
    std::string path = join(folder, name);
    std::error_code error;
    for (int n = 2; fs::exists(path, error); n++) {
        path = join(folder, wanted.stem().string() + ' ' + std::to_string(n) + wanted.extension().string());
    }
    return path;
}

}  // namespace kortavo::files
