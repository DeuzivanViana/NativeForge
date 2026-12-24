#include "photo.h"

#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

constexpr int kLongestSide = 1600;

SDL_Texture* current = nullptr;
std::string currentPath;

// Phones store photos as the sensor saw them and note the rotation in the file's EXIF block.
// Returns the EXIF orientation (1 to 8), or 1 when there is none.
int exifOrientation(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> data(128 * 1024);
    file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<size_t>(file.gcount()));
    if (data.size() < 4 || data[0] != 0xff || data[1] != 0xd8) return 1;  // not a JPEG
    size_t at = 2;
    while (at + 4 <= data.size() && data[at] == 0xff) {
        const size_t length = data[at + 2] << 8 | data[at + 3];
        const size_t tiff = at + 10;  // after the marker, the length and "Exif\0\0"
        if (data[at + 1] == 0xe1 && tiff + 8 <= data.size() && data[at + 4] == 'E' && data[at + 5] == 'x') {
            const bool little = data[tiff] == 'I';
            auto read = [&](size_t offset, int bytes) -> size_t {
                if (offset + bytes > data.size()) return 0;
                size_t value = 0;
                for (int i = 0; i < bytes; i++) value = value << 8 | data[offset + (little ? bytes - 1 - i : i)];
                return value;
            };
            const size_t directory = tiff + read(tiff + 4, 4);
            const size_t entries = read(directory, 2);
            for (size_t i = 0; i < entries; i++) {
                const size_t entry = directory + 2 + i * 12;
                if (read(entry, 2) != 0x0112) continue;
                const int value = static_cast<int>(read(entry + 8, 2));
                return value >= 1 && value <= 8 ? value : 1;
            }
            return 1;
        }
        if (data[at + 1] == 0xda || length < 2) break;  // the picture itself starts here
        at += 2 + length;
    }
    return 1;
}

// Replaces `surface` by the result of an operation on it.
bool replace(SDL_Surface*& surface, SDL_Surface* result) {
    if (result == nullptr) return false;
    SDL_DestroySurface(surface);
    surface = result;
    return true;
}

}  // namespace

bool importPhoto(const std::string& source, const std::string& target) {
    SDL_Surface* picture = IMG_Load(source.c_str());
    if (picture == nullptr) return false;
    const int longest = std::max(picture->w, picture->h);
    bool ok = true;
    if (longest > kLongestSide) {
        const int w = std::max(1, picture->w * kLongestSide / longest), h = std::max(1, picture->h * kLongestSide / longest);
        ok = replace(picture, SDL_ConvertSurface(picture, SDL_PIXELFORMAT_RGBA32)) &&
             replace(picture, SDL_ScaleSurface(picture, w, h, SDL_SCALEMODE_LINEAR));
    }
    const int orientation = exifOrientation(source);
    if (orientation == 2 || orientation == 5 || orientation == 7) SDL_FlipSurface(picture, SDL_FLIP_HORIZONTAL);
    if (orientation == 4) SDL_FlipSurface(picture, SDL_FLIP_VERTICAL);
    const float turn = orientation == 3 ? 180.0f : orientation == 6 || orientation == 7 ? 90.0f : orientation == 5 || orientation == 8 ? 270.0f : 0.0f;
    if (ok && turn != 0) ok = replace(picture, SDL_RotateSurface(picture, turn));
    ok = ok && IMG_SaveJPG(picture, target.c_str(), 88);
    SDL_DestroySurface(picture);
    return ok;
}

SDL_Texture* photoTexture(SDL_Renderer* renderer, const std::string& path) {
    if (path != currentPath) {
        forgetPhoto();
        currentPath = path;
        current = IMG_LoadTexture(renderer, path.c_str());
    }
    return current;
}

void forgetPhoto() {
    if (current != nullptr) SDL_DestroyTexture(current);
    current = nullptr;
    currentPath.clear();
}
