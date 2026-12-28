#include "device_session.h"

#include <utility>

namespace vigil::link {

DeviceSession::DeviceSession(ByteStream& stream, const Pairing& pairing, std::string name, std::vector<uint8_t>& frame, FrameAnalyzer& analyzer)
    : channel_(stream), pairing_(pairing), name_(std::move(name)), frame_(frame), analyzer_(analyzer) {}

bool DeviceSession::open() {
    std::vector<uint8_t> body;
    if (!channel_.receive(MessageType::Challenge, body)) return false;
    const auto challenge = decodeChallenge(body);
    if (!challenge || challenge->version != kProtocolVersion) return false;

    Hello hello;
    hello.proof = proofFor(pairing_.key, challenge->nonce, pairing_.certificate);
    hello.mostPixels = static_cast<uint32_t>(frame_.size());
    hello.name = name_;
    if (!channel_.send(MessageType::Hello, encode(hello))) return false;

    MessageHeader header;
    return channel_.readHeader(header) && header.type == MessageType::Settings && applySettings(header.length);
}

bool DeviceSession::serve() {
    MessageHeader header;
    if (!channel_.readHeader(header)) return false;
    switch (header.type) {
        case MessageType::Settings: return applySettings(header.length);
        case MessageType::Frame: return answerFrame(header.length);
        default: return false;
    }
}

bool DeviceSession::applySettings(uint32_t length) {
    std::vector<uint8_t> body(length);
    if (!channel_.readBody(body.data(), body.size())) return false;
    const auto settings = decodeSettings(body);
    if (!settings) return false;
    analyzer_.configure(*settings);
    return true;
}

bool DeviceSession::answerFrame(uint32_t length) {
    std::vector<uint8_t> head(FrameHeader::kSize);
    if (length <= head.size() || !channel_.readBody(head.data(), head.size())) return false;
    const auto header = decodeFrameHeader(head);
    if (!header || header->pixels() != length - head.size() || header->pixels() > frame_.size()) return false;
    if (!channel_.readBody(frame_.data(), header->pixels())) return false;

    Report report;
    report.frame = header->number;
    report.verdict = analyzer_.analyze({frame_.data(), header->width, header->height}, header->time);
    report.health = analyzer_.health();
    return channel_.send(MessageType::Report, encode(report));
}

}  // namespace vigil::link
