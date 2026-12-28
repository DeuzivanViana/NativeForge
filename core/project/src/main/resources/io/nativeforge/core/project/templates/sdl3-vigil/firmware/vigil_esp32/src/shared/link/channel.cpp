#include "channel.h"

namespace vigil::link {
namespace {

constexpr size_t kHeaderSize = 4;

std::vector<uint8_t> startMessage(MessageType type, size_t length) {
    return {static_cast<uint8_t>(type), static_cast<uint8_t>(length), static_cast<uint8_t>(length >> 8), static_cast<uint8_t>(length >> 16)};
}

}  // namespace

bool Channel::readHeader(MessageHeader& header) {
    uint8_t bytes[kHeaderSize];
    if (!stream_.read(bytes, sizeof bytes)) return false;
    header.type = static_cast<MessageType>(bytes[0]);
    header.length = static_cast<uint32_t>(bytes[1] | bytes[2] << 8 | bytes[3] << 16);
    return header.length > 0 && header.length <= longestBody(header.type);
}

bool Channel::receive(MessageType type, std::vector<uint8_t>& body) {
    MessageHeader header;
    if (!readHeader(header) || header.type != type) return false;
    body.resize(header.length);
    return stream_.read(body.data(), body.size());
}

bool Channel::send(MessageType type, const std::vector<uint8_t>& body) {
    std::vector<uint8_t> message = startMessage(type, body.size());
    message.insert(message.end(), body.begin(), body.end());
    return stream_.write(message.data(), message.size());
}

bool Channel::sendFrame(const FrameHeader& header, const uint8_t* pixels) {
    std::vector<uint8_t> message = startMessage(MessageType::Frame, FrameHeader::kSize + header.pixels());
    const std::vector<uint8_t> head = encode(header);
    message.insert(message.end(), head.begin(), head.end());
    return stream_.write(message.data(), message.size()) && stream_.write(pixels, header.pixels());
}

}  // namespace vigil::link
