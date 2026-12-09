// DEFLATE (RFC 1951), the compression inside ZIP, APK, JAR and gzip files, written out so the
// example needs no library for it. A real app could link zlib (-lz, part of Android) instead:
// this decoder is here to show how it works. It streams: memory use stays at a 64 KB window
// whatever the size of the file.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common.h"

namespace inode::deflate {

// CRC-32 as ZIP and gzip use it. Start with crc = 0 and feed the data in pieces.
uint32_t crc32(uint32_t crc, const void* data, size_t size);

// Where compressed bytes come from.
class Source {
public:
    virtual ~Source() = default;
    // Up to `capacity` bytes into `buffer`; 0 at the end, -1 on a read error (see error()).
    virtual long read(uint8_t* buffer, size_t capacity) = 0;
    virtual std::string error() const { return "Read error"; }
};

// Where decompressed bytes go.
class Sink {
public:
    virtual ~Sink() = default;
    // Returns false to stop decoding (the data is complete, or writing failed).
    virtual bool write(const uint8_t* data, size_t size) = 0;
};

// Collects everything in memory, up to a limit (then write() returns false).
class MemorySink : public Sink {
public:
    explicit MemorySink(size_t limit) : limit_(limit) {}
    bool write(const uint8_t* data, size_t size) override;
    std::vector<uint8_t> bytes;

private:
    size_t limit_;
};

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

// Decodes one raw DEFLATE stream into `out`. Stops early, with success, when the sink returns
// false; then `stopped` (if given) is set. Checks `cancel` now and then.
Status inflate(BitReader& in, Sink& out, const std::atomic<bool>* cancel = nullptr, bool* stopped = nullptr);

// A gzip file: one or more members, each a header, a DEFLATE stream and a CRC-32 trailer.
struct GzipHeader {
    std::string name;  // the original file name, when the header has one
    int64_t modified = 0;
};
bool isGzip(const uint8_t* bytes, size_t size);
Status gunzip(Source& in, Sink& out, const std::atomic<bool>* cancel = nullptr, GzipHeader* header = nullptr);

}  // namespace inode::deflate
