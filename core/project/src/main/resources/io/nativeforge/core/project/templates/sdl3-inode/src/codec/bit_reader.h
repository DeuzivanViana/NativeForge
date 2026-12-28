#pragma once

#include "codec/stream.h"

namespace inode::codec {

// A buffered reader over a Source that hands out single bits (for DEFLATE) or whole bytes
// (for the headers around it). Bits come least significant first, as RFC 1951 orders them.
class BitReader {
public:
    explicit BitReader(Source& source) : source_(source) {}

    // Makes at least `count` (<= 32) bits available; false at the end of the input.
    bool need(int count);
    uint32_t peek(int count) const { return static_cast<uint32_t>(bits_ & ((uint64_t{1} << count) - 1)); }
    void drop(int count) {
        bits_ >>= count;
        available_ -= count;
    }
    int available() const { return available_; }
    // Skips to the next byte boundary (stored blocks and the end of a stream start there).
    void alignToByte() { drop(available_ % 8); }
    // A byte-aligned byte; false at the end of the input.
    bool readByte(uint8_t& byte);
    bool readBytes(uint8_t* out, size_t count);
    // True once the source said there is no more input and every buffered byte was used.
    bool atEnd();
    bool failed() const { return failed_; }
    std::string error() const { return source_.error(); }

private:
    bool fill();

    Source& source_;
    uint8_t buffer_[16384];
    size_t position_ = 0, size_ = 0;
    uint64_t bits_ = 0;
    int available_ = 0;
    bool ended_ = false, failed_ = false;
};

}  // namespace inode::codec
