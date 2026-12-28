#pragma once

#include <cstddef>
#include <cstdint>

namespace inode::codec {

// CRC-32 as ZIP and gzip use it. Start with crc = 0 and feed the data in pieces.
uint32_t crc32(uint32_t crc, const void* data, size_t size);

}  // namespace inode::codec
