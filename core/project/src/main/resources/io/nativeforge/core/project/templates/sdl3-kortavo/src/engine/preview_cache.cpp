#include "engine/preview_cache.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>

#include "base/files.h"

namespace kortavo::engine {
namespace {

using File = std::unique_ptr<std::FILE, int (*)(std::FILE*)>;

constexpr int kLargestSide = 1024;
constexpr size_t kMostPictures = 900;  // of one file: about 40 MB

// Before the pixels of each picture, which take two bytes each.
struct Head {
    int64_t time;
    int32_t width, height;
};

File open(const std::string& path, const char* mode) { return {std::fopen(path.c_str(), mode), std::fclose}; }

bool readHead(std::FILE* file, Head& head) {
    return std::fread(&head, sizeof head, 1, file) == 1 && head.width > 0 && head.height > 0 && head.width <= kLargestSide && head.height <= kLargestSide;
}

size_t countOf(const Head& head) { return static_cast<size_t>(head.width) * static_cast<size_t>(head.height); }

uint16_t packed(const uint8_t* p) { return static_cast<uint16_t>((p[0] >> 3) << 11 | (p[1] >> 2) << 5 | p[2] >> 3); }

void unpack(uint16_t value, uint8_t* p) {
    const int r = value >> 11, g = value >> 5 & 63, b = value & 31;
    p[0] = static_cast<uint8_t>(r << 3 | r >> 2);
    p[1] = static_cast<uint8_t>(g << 2 | g >> 4);
    p[2] = static_cast<uint8_t>(b << 3 | b >> 2);
    p[3] = 255;
}

}  // namespace

PreviewCache::PreviewCache(std::string folder) : folder_(std::move(folder)) {
    std::error_code error;
    if (!folder_.empty()) std::filesystem::create_directories(folder_, error);
}

std::string PreviewCache::pathFor(const timeline::Asset& asset, const char* extension) const {
    if (folder_.empty()) return {};
    // With its size: another file may come under the name of one that was deleted.
    std::error_code error;
    const auto size = std::filesystem::file_size(asset.path, error);
    return files::join(folder_, files::nameOf(asset.path) + '.' + std::to_string(error ? 0 : size) + extension);
}

PreviewCache::Index& PreviewCache::indexOf(const timeline::Asset& asset) {
    const auto [index, isNew] = indexes_.try_emplace(asset.id);
    if (!isNew) return index->second;
    const std::string path = pathFor(asset, ".pictures");
    const File file = open(path, "rb");
    if (!file) return index->second;
    std::error_code error;
    const auto size = static_cast<long>(std::filesystem::file_size(path, error));
    Head head{};
    for (;;) {
        const long at = std::ftell(file.get());
        if (!readHead(file.get(), head)) break;
        const long next = at + static_cast<long>(sizeof head + countOf(head) * 2);
        if (next > size || std::fseek(file.get(), next, SEEK_SET) != 0) break;  // the program ended while it was written
        index->second[head.time] = at;
    }
    return index->second;
}

std::shared_ptr<const Pixels> PreviewCache::picture(const timeline::Asset& asset, Micros time) {
    if (folder_.empty()) return nullptr;
    const std::lock_guard lock(mutex_);
    const Index& index = indexOf(asset);
    const auto place = index.find(time);
    if (place == index.end()) return nullptr;
    const File file = open(pathFor(asset, ".pictures"), "rb");
    Head head{};
    if (!file || std::fseek(file.get(), place->second, SEEK_SET) != 0 || !readHead(file.get(), head)) return nullptr;
    std::vector<uint16_t> values(countOf(head));
    if (std::fread(values.data(), 2, values.size(), file.get()) != values.size()) return nullptr;
    auto pixels = std::make_shared<Pixels>(Pixels::blank(head.width, head.height));
    for (size_t i = 0; i < values.size(); i++) unpack(values[i], pixels->rgba.data() + i * 4);
    return pixels;
}

void PreviewCache::add(const timeline::Asset& asset, Micros time, const Pixels& pixels) {
    if (folder_.empty() || pixels.empty()) return;
    const std::lock_guard lock(mutex_);
    Index& index = indexOf(asset);
    if (index.size() >= kMostPictures || index.count(time) != 0) return;
    const Head head{time, pixels.width, pixels.height};
    std::vector<uint16_t> values(countOf(head));
    for (size_t i = 0; i < values.size(); i++) values[i] = packed(pixels.rgba.data() + i * 4);
    const File file = open(pathFor(asset, ".pictures"), "ab");
    if (!file || std::fseek(file.get(), 0, SEEK_END) != 0) return;
    const long at = std::ftell(file.get());
    if (std::fwrite(&head, sizeof head, 1, file.get()) == 1 && std::fwrite(values.data(), 2, values.size(), file.get()) == values.size()) index[time] = at;
}

std::shared_ptr<const audio::Waveform> PreviewCache::waveform(const timeline::Asset& asset) const {
    if (folder_.empty()) return nullptr;
    const auto bytes = files::read(pathFor(asset, ".wave"));
    if (!bytes || bytes->empty()) return nullptr;
    auto waveform = std::make_shared<audio::Waveform>();
    for (const char byte : *bytes) waveform->peaks.push_back(static_cast<float>(static_cast<unsigned char>(byte)) / 255);
    return waveform;
}

void PreviewCache::add(const timeline::Asset& asset, const audio::Waveform& waveform) const {
    if (folder_.empty()) return;
    std::string bytes;
    for (const float peak : waveform.peaks) bytes += static_cast<char>(static_cast<unsigned char>(std::min(std::max(peak, 0.0f), 1.0f) * 255 + 0.5f));
    (void)files::write(pathFor(asset, ".wave"), bytes);
}

}  // namespace kortavo::engine
