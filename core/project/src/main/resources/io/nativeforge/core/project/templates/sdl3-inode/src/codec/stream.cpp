#include "codec/stream.h"

#include <algorithm>

namespace inode::codec {

bool MemorySink::write(const uint8_t* data, size_t size) {
    size_t room = limit_ - std::min(limit_, bytes.size());
    bytes.insert(bytes.end(), data, data + std::min(size, room));
    return size <= room;
}

}  // namespace inode::codec
