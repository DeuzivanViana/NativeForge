// What the phone and the ESP32 say to each other. docs/PROTOCOL.md describes the conversation.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../vision/settings.h"
#include "../vision/watcher.h"

namespace vigil::link {

constexpr uint8_t kProtocolVersion = 1;

enum class MessageType : uint8_t {
    Challenge = 1,  // phone: prove that you have the pairing key
    Hello = 2,      // ESP32: the proof, and what it can do
    Settings = 3,   // phone: what to look for; the first one also means "welcome"
    Frame = 4,      // phone: a picture
    Report = 5,     // ESP32: what is in it. The phone sends the next frame only after this
};

// The longest body of each message. Anything longer ends the connection before a byte of it is stored.
size_t longestBody(MessageType type);

using Digest = std::array<uint8_t, 32>;

struct Challenge {
    uint8_t version = kProtocolVersion;
    Digest nonce{};
};

struct Hello {
    uint8_t version = kProtocolVersion;
    Digest proof{};
    uint32_t mostPixels = 0;  // of a frame it has memory for
    std::string name;
};

struct FrameHeader {
    static constexpr size_t kSize = 12;

    uint32_t number = 0;
    uint32_t time = 0;  // milliseconds, by the phone's clock
    uint16_t width = 0, height = 0;

    uint32_t pixels() const { return static_cast<uint32_t>(width) * height; }
};

struct DeviceHealth {
    uint32_t freeMemory = 0;       // bytes
    uint16_t analysisTime = 0;     // milliseconds
    int8_t signal = 0;             // Wi-Fi, dBm
    vision::Heat heat = vision::Heat::NoSensor;
};

struct Report {
    uint32_t frame = 0;
    vision::Verdict verdict;
    DeviceHealth health;
};

std::vector<uint8_t> encode(const Challenge& message);
std::vector<uint8_t> encode(const Hello& message);
std::vector<uint8_t> encode(const vision::DetectionSettings& message);
std::vector<uint8_t> encode(const FrameHeader& message);  // the pixels follow it
std::vector<uint8_t> encode(const Report& message);

// Nothing when the bytes are not exactly such a message with sensible values.
std::optional<Challenge> decodeChallenge(const std::vector<uint8_t>& body);
std::optional<Hello> decodeHello(const std::vector<uint8_t>& body);
std::optional<vision::DetectionSettings> decodeSettings(const std::vector<uint8_t>& body);
std::optional<FrameHeader> decodeFrameHeader(const std::vector<uint8_t>& body);
std::optional<Report> decodeReport(const std::vector<uint8_t>& body);

}  // namespace vigil::link
