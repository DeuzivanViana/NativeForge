// The ESP32's side of the conversation with the phone, from the proof to the last report. It knows nothing of Wi-Fi, pins
// or Arduino, so the tests run it on a computer against the real phone side.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "channel.h"
#include "pairing.h"

namespace vigil::link {

// Looks at frames. The device answers each one with what this returns.
class FrameAnalyzer {
public:
    virtual ~FrameAnalyzer() = default;
    virtual void configure(const vision::DetectionSettings& settings) = 0;
    virtual vision::Verdict analyze(const vision::GrayImage& frame, uint32_t time) = 0;
    virtual DeviceHealth health() = 0;
};

class DeviceSession {
public:
    // `frame` is where pictures are received; its size is the largest one the device accepts.
    DeviceSession(ByteStream& stream, const Pairing& pairing, std::string name, std::vector<uint8_t>& frame, FrameAnalyzer& analyzer);

    // Proves who the device is and waits for the settings. False when the phone does not accept it.
    bool open();
    // Waits for the next message and answers it. False when the connection is over.
    bool serve();

private:
    bool applySettings(uint32_t length);
    bool answerFrame(uint32_t length);

    Channel channel_;
    const Pairing& pairing_;
    std::string name_;
    std::vector<uint8_t>& frame_;
    FrameAnalyzer& analyzer_;
};

}  // namespace vigil::link
