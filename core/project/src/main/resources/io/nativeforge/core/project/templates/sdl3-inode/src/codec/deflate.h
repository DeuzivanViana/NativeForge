#pragma once

#include <atomic>

#include "base/status.h"
#include "codec/stream.h"

namespace inode::codec {

// Compresses everything in `in` into one raw DEFLATE stream (RFC 1951), about as small as zlib's default level.
// Succeeds early when the sink stops taking data, as inflate() does.
Status deflate(Source& in, Sink& out, const std::atomic<bool>* cancel = nullptr);

}  // namespace inode::codec
