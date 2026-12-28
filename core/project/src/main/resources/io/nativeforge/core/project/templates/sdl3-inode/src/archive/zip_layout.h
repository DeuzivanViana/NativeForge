// The numbers and records ZIP readers and writers agree on (PKWARE's APPNOTE.TXT). Integers are little-endian.
#pragma once

#include <cstdint>
#include <string>

namespace inode::archive::zip {

constexpr uint32_t kLocalHeader = 0x04034B50;
constexpr uint32_t kCentralHeader = 0x02014B50;
constexpr uint32_t kEndOfDirectory = 0x06054B50;
constexpr uint32_t kZip64Locator = 0x07064B50;
constexpr uint32_t kZip64End = 0x06064B50;
constexpr uint16_t kZip64Extra = 0x0001;
constexpr uint32_t kTooBig = 0xFFFFFFFF;  // "see the ZIP64 field"

constexpr uint16_t kStored = 0, kDeflated = 8;
constexpr uint16_t kUtf8Names = 0x800;  // a general purpose flag

inline uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
inline uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}
inline uint64_t le64(const uint8_t* p) { return le32(p) | static_cast<uint64_t>(le32(p + 4)) << 32; }

inline void put(std::string& out, uint64_t value, int bytes) {
    for (int i = 0; i < bytes; i++) out += static_cast<char>(value >> (8 * i) & 0xFF);
}
inline void put16(std::string& out, uint64_t value) { put(out, value, 2); }
inline void put32(std::string& out, uint64_t value) { put(out, value, 4); }
inline void put64(std::string& out, uint64_t value) { put(out, value, 8); }

}  // namespace inode::archive::zip
