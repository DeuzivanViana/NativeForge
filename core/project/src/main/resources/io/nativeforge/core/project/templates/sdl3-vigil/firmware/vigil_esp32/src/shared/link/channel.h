// Messages over a stream of bytes: one byte of type, three of length (little end first) and the body.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "messages.h"

namespace vigil::link {

// An encrypted connection. Both calls wait until everything is through; false means that the connection is over.
class ByteStream {
public:
    virtual ~ByteStream() = default;
    virtual bool read(void* out, size_t size) = 0;
    virtual bool write(const void* data, size_t size) = 0;
};

struct MessageHeader {
    MessageType type{};
    uint32_t length = 0;
};

class Channel {
public:
    explicit Channel(ByteStream& stream) : stream_(stream) {}

    // False when the connection is over or the header is not of a known message of a sensible length.
    bool readHeader(MessageHeader& header);
    bool readBody(void* out, size_t size) { return stream_.read(out, size); }
    // A whole message, which must be of this type.
    bool receive(MessageType type, std::vector<uint8_t>& body);

    bool send(MessageType type, const std::vector<uint8_t>& body);
    bool sendFrame(const FrameHeader& header, const uint8_t* pixels);

private:
    ByteStream& stream_;
};

}  // namespace vigil::link
