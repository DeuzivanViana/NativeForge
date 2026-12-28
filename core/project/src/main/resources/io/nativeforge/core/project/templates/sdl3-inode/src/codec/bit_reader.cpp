#include "codec/bit_reader.h"

#include <algorithm>
#include <cstring>

namespace inode::codec {

bool BitReader::fill() {
    if (ended_ || failed_) return false;
    long count = source_.read(buffer_, sizeof buffer_);
    if (count < 0) failed_ = true;
    if (count <= 0) {
        ended_ = true;
        return false;
    }
    position_ = 0;
    size_ = static_cast<size_t>(count);
    return true;
}

bool BitReader::need(int count) {
    while (available_ < count) {
        if (position_ == size_ && !fill()) return false;
        bits_ |= static_cast<uint64_t>(buffer_[position_++]) << available_;
        available_ += 8;
    }
    return true;
}

bool BitReader::readByte(uint8_t& byte) {
    if (available_ >= 8) {
        byte = static_cast<uint8_t>(bits_);
        drop(8);
        return true;
    }
    if (position_ == size_ && !fill()) return false;
    byte = buffer_[position_++];
    return true;
}

bool BitReader::readBytes(uint8_t* out, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (!readByte(out[i])) return false;
    }
    return true;
}

bool BitReader::atEnd() {
    return available_ == 0 && position_ == size_ && !fill();
}

}  // namespace inode::codec
