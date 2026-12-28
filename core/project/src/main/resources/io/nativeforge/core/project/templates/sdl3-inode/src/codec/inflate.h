// DEFLATE (RFC 1951), the compression inside ZIP, APK, JAR and gzip files, written out so the
// example needs no library for it. A real app could link zlib (-lz, part of Android) instead:
// this decoder is here to show how it works. It streams: memory use stays at a 64 KB window
// whatever the size of the file.
#pragma once

#include <atomic>

#include "base/status.h"
#include "codec/bit_reader.h"

namespace inode::codec {

// Decodes one raw DEFLATE stream into `out`. Stops early, with success, when the sink returns
// false; then `stopped` (if given) is set. Checks `cancel` now and then.
Status inflate(BitReader& in, Sink& out, const std::atomic<bool>* cancel = nullptr, bool* stopped = nullptr);

}  // namespace inode::codec
