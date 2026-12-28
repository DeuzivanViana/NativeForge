// Bytes in and bytes out, in pieces: what decoders, encoders, archives and files have in common.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace inode::codec {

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

}  // namespace inode::codec
