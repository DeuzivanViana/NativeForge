// Message digests, to compare files with the checksums that download pages publish.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace inode::codec {

class Digest {
public:
    virtual ~Digest() = default;
    virtual const char* name() const = 0;
    virtual void add(const uint8_t* data, size_t size) = 0;
    // The digest in hexadecimal. Nothing can be added afterwards.
    virtual std::string finish() = 0;
};

// CRC-32, MD5, SHA-1 and SHA-256, ready to be fed with the same data.
std::vector<std::unique_ptr<Digest>> standardDigests();

}  // namespace inode::codec
