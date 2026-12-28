#include "messages.h"

#include "bytes.h"

namespace vigil::link {
namespace {

constexpr size_t kLongestName = 32;
constexpr int kThousandths = 1000;

template <typename Message>
std::optional<Message> ifFinished(const ByteReader& reader, const Message& message, bool sensible = true) {
    return reader.finished() && sensible ? std::optional(message) : std::nullopt;
}

bool isKind(vision::Kind kind) { return static_cast<int>(kind) < vision::kKinds; }

bool isInFrame(const vision::Area& area) {
    return area.x >= 0 && area.y >= 0 && area.width >= 0 && area.height >= 0 && area.x + area.width <= kThousandths &&
           area.y + area.height <= kThousandths;
}

// Names are shown on screens and in the web panel: printable ASCII only.
bool isName(const std::string& name) {
    if (name.empty() || name.size() > kLongestName) return false;
    for (const char c : name) {
        if (c < ' ' || c > '~') return false;
    }
    return true;
}

}  // namespace

size_t longestBody(MessageType type) {
    switch (type) {
        case MessageType::Challenge: return 64;
        case MessageType::Hello: return 128;
        case MessageType::Settings: return 16;
        case MessageType::Frame: return FrameHeader::kSize + 640 * 480;
        case MessageType::Report: return 128;
    }
    return 0;
}

std::vector<uint8_t> encode(const Challenge& message) {
    return ByteWriter().number(message.version).raw(message.nonce.data(), message.nonce.size()).take();
}

std::optional<Challenge> decodeChallenge(const std::vector<uint8_t>& body) {
    ByteReader reader(body);
    Challenge message;
    message.version = reader.number<uint8_t>();
    reader.raw(message.nonce.data(), message.nonce.size());
    return ifFinished(reader, message);
}

std::vector<uint8_t> encode(const Hello& message) {
    return ByteWriter().number(message.version).raw(message.proof.data(), message.proof.size()).number(message.mostPixels).text(message.name).take();
}

std::optional<Hello> decodeHello(const std::vector<uint8_t>& body) {
    ByteReader reader(body);
    Hello message;
    message.version = reader.number<uint8_t>();
    reader.raw(message.proof.data(), message.proof.size());
    message.mostPixels = reader.number<uint32_t>();
    message.name = reader.text();
    return ifFinished(reader, message, isName(message.name));
}

std::vector<uint8_t> encode(const vision::DetectionSettings& message) {
    return ByteWriter().number(static_cast<uint8_t>(message.sensitivity)).number(message.kinds).number(message.quietSeconds).take();
}

std::optional<vision::DetectionSettings> decodeSettings(const std::vector<uint8_t>& body) {
    ByteReader reader(body);
    const auto sensitivity = reader.number<uint8_t>();
    vision::DetectionSettings message;
    message.sensitivity = static_cast<vision::Sensitivity>(sensitivity);
    message.kinds = reader.number<uint8_t>();
    message.quietSeconds = reader.number<uint8_t>();
    return ifFinished(reader, message, sensitivity <= static_cast<uint8_t>(vision::Sensitivity::High) && message.quietSeconds > 0);
}

std::vector<uint8_t> encode(const FrameHeader& message) {
    return ByteWriter().number(message.number).number(message.time).number(message.width).number(message.height).take();
}

std::optional<FrameHeader> decodeFrameHeader(const std::vector<uint8_t>& body) {
    ByteReader reader(body);
    FrameHeader message;
    message.number = reader.number<uint32_t>();
    message.time = reader.number<uint32_t>();
    message.width = reader.number<uint16_t>();
    message.height = reader.number<uint16_t>();
    return ifFinished(reader, message, message.width >= 16 && message.height >= 16);
}

std::vector<uint8_t> encode(const Report& message) {
    const vision::Analysis& analysis = message.verdict.analysis;
    const vision::Alarm& alarm = message.verdict.alarm;
    ByteWriter writer;
    writer.number(message.frame).number(static_cast<uint8_t>(alarm.active)).number(static_cast<uint8_t>(alarm.kind)).number(alarm.confidence);
    writer.number(analysis.activity).number(analysis.brightness).number(analysis.noise).number(static_cast<uint8_t>(analysis.learning));
    writer.number(message.health.freeMemory).number(message.health.analysisTime).number(message.health.signal);
    writer.number(static_cast<uint8_t>(message.health.heat)).number(static_cast<uint8_t>(analysis.count));
    for (int i = 0; i < analysis.count; i++) {
        const vision::Detection& found = analysis.detections[static_cast<size_t>(i)];
        writer.number(static_cast<uint8_t>(found.kind)).number(found.confidence);
        writer.number(found.area.x).number(found.area.y).number(found.area.width).number(found.area.height);
    }
    return writer.take();
}

std::optional<Report> decodeReport(const std::vector<uint8_t>& body) {
    ByteReader reader(body);
    Report message;
    vision::Analysis& analysis = message.verdict.analysis;
    vision::Alarm& alarm = message.verdict.alarm;
    message.frame = reader.number<uint32_t>();
    alarm.active = reader.number<uint8_t>() != 0;
    alarm.kind = static_cast<vision::Kind>(reader.number<uint8_t>());
    alarm.confidence = reader.number<uint8_t>();
    analysis.activity = reader.number<uint16_t>();
    analysis.brightness = reader.number<uint8_t>();
    analysis.noise = reader.number<uint8_t>();
    analysis.learning = reader.number<uint8_t>() != 0;
    message.health.freeMemory = reader.number<uint32_t>();
    message.health.analysisTime = reader.number<uint16_t>();
    message.health.signal = reader.number<int8_t>();
    const auto heat = reader.number<uint8_t>();
    message.health.heat = static_cast<vision::Heat>(heat);
    const int count = reader.number<uint8_t>();
    bool sensible = isKind(alarm.kind) && alarm.confidence <= 100 && analysis.activity <= kThousandths &&
                    heat <= static_cast<uint8_t>(vision::Heat::Body) && count <= vision::Analysis::kMostDetections;
    for (int i = 0; sensible && i < count; i++) {
        vision::Detection found;
        found.kind = static_cast<vision::Kind>(reader.number<uint8_t>());
        found.confidence = reader.number<uint8_t>();
        found.area.x = reader.number<int16_t>();
        found.area.y = reader.number<int16_t>();
        found.area.width = reader.number<int16_t>();
        found.area.height = reader.number<int16_t>();
        sensible = isKind(found.kind) && found.confidence <= 100 && isInFrame(found.area);
        analysis.add(found);
    }
    return ifFinished(reader, message, sensible);
}

}  // namespace vigil::link
