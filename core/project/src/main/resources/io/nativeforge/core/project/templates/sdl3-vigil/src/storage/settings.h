// What the user chose, and its file.
#pragma once

#include <cstdint>
#include <string>

#include "media/picture.h"
#include "storage/sealed_file.h"
#include "vision/settings.h"

namespace vigil::storage {

// The pictures the ESP32 gets.
enum class StreamQuality : uint8_t { Light, Standard, Sharp };
struct StreamProfile {
    const char* name;
    int longSide, shortSide;
    int framesPerSecond;
};
const StreamProfile& profileOf(StreamQuality quality);
constexpr int kStreamQualities = 3;

// The recordings.
enum class VideoQuality : uint8_t { Small, Medium, Large };
struct VideoProfile {
    const char* name;
    media::Size size;
    int bitsPerSecond;
};
const VideoProfile& profileOf(VideoQuality quality);
constexpr int kVideoQualities = 3;

// Who looks at the pictures. The phone never depends on an ESP32: with Automatic it takes over whenever there is none.
enum class AnalysisBy : uint8_t { Automatic, PhoneOnly };

struct Settings {
    bool armed = true;
    bool frontCamera = false;
    StreamQuality stream = StreamQuality::Standard;
    VideoQuality video = VideoQuality::Medium;
    vision::DetectionSettings detection;
    uint16_t storageLimitMb = 1024;
    AnalysisBy analysis = AnalysisBy::Automatic;

    bool operator==(const Settings& other) const;
};

security::Bytes encode(const Settings& settings);
// What is missing or makes no sense keeps its usual value.
Settings decodeSettings(const security::Bytes& bytes);

}  // namespace vigil::storage
