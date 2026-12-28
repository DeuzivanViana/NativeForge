#pragma once

#include <atomic>
#include <string>

#include "base/status.h"
#include "codec/stream.h"

namespace inode::codec {

// A gzip file: one or more members, each a header, a DEFLATE stream and a CRC-32 trailer.
struct GzipHeader {
    std::string name;  // the original file name, when the header has one
    int64_t modified = 0;
};
bool isGzip(const uint8_t* bytes, size_t size);
Status gunzip(Source& in, Sink& out, const std::atomic<bool>* cancel = nullptr, GzipHeader* header = nullptr);

}  // namespace inode::codec
