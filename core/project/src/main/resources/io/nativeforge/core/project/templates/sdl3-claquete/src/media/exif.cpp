#include "media/exif.h"

#include <cstring>

namespace claquete::media {
namespace {

constexpr uint16_t kOrientation = 0x0112;

// Numbers of a TIFF header, which says itself in which order their bytes are. Everything outside of it is 0.
class Tiff {
public:
    Tiff(const uint8_t* data, size_t size) : data_(data), size_(size), little_(size > 1 && data[0] == 'I') {}

    uint32_t number(size_t at, size_t bytes) const {
        if (at + bytes > size_ || at + bytes < at) return 0;
        uint32_t value = 0;
        for (size_t i = 0; i < bytes; i++) value = value << 8 | data_[little_ ? at + bytes - 1 - i : at + i];
        return value;
    }

private:
    const uint8_t* data_;
    size_t size_;
    bool little_;
};

int rotationIn(const Tiff& tiff) {
    const size_t directory = tiff.number(4, 4);
    const uint32_t entries = tiff.number(directory, 2);
    for (uint32_t i = 0; i < entries; i++) {
        const size_t entry = directory + 2 + size_t{i} * 12;
        if (tiff.number(entry, 2) != kOrientation) continue;
        switch (tiff.number(entry + 8, 2)) {
            case 3:
            case 4: return 180;
            case 5:
            case 6: return 90;
            case 7:
            case 8: return 270;
            default: return 0;
        }
    }
    return 0;
}

}  // namespace

int exifRotation(const uint8_t* file, size_t size) {
    if (size < 4 || file[0] != 0xFF || file[1] != 0xD8) return 0;
    for (size_t at = 2; at + 4 <= size && file[at] == 0xFF;) {
        const uint8_t marker = file[at + 1];
        const size_t length = size_t{file[at + 2]} << 8 | file[at + 3];
        if (marker == 0xDA || length < 2 || at + 2 + length > size) return 0;  // the picture itself begins
        const uint8_t* content = file + at + 4;
        constexpr char kExif[] = "Exif\0";
        if (marker == 0xE1 && length > 2 + sizeof kExif && std::memcmp(content, kExif, sizeof kExif) == 0) {
            return rotationIn({content + sizeof kExif, length - 2 - sizeof kExif});
        }
        at += 2 + length;
    }
    return 0;
}

}  // namespace claquete::media
