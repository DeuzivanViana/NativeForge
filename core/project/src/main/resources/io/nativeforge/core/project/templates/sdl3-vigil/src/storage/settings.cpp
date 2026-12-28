#include "storage/settings.h"

#include <algorithm>
#include <array>

#include "link/bytes.h"
#include "link/messages.h"

namespace vigil::storage {
namespace {

constexpr uint8_t kVersion = 1;
constexpr uint16_t kLeastStorage = 128, kMostStorage = 32 * 1024;  // megabytes

constexpr std::array<StreamProfile, kStreamQualities> kStreams = {{
    {"Light", 160, 120, 6},
    {"Standard", 320, 240, 10},
    {"Sharp", 640, 480, 10},
}};
constexpr std::array<VideoProfile, kVideoQualities> kVideos = {{
    {"480p", {640, 480}, 1'000'000},
    {"720p", {1280, 720}, 2'500'000},
    {"1080p", {1920, 1080}, 5'000'000},
}};

template <typename Choice>
Choice choiceOf(uint8_t value, Choice last) {
    return static_cast<Choice>(std::min(value, static_cast<uint8_t>(last)));
}

}  // namespace

const StreamProfile& profileOf(StreamQuality quality) { return kStreams[static_cast<size_t>(quality)]; }
const VideoProfile& profileOf(VideoQuality quality) { return kVideos[static_cast<size_t>(quality)]; }

bool Settings::operator==(const Settings& other) const { return encode(*this) == encode(other); }

security::Bytes encode(const Settings& settings) {
    const security::Bytes detection = link::encode(settings.detection);
    return link::ByteWriter()
        .number(kVersion)
        .number(static_cast<uint8_t>(settings.armed))
        .number(static_cast<uint8_t>(settings.frontCamera))
        .number(static_cast<uint8_t>(settings.stream))
        .number(static_cast<uint8_t>(settings.video))
        .number(settings.storageLimitMb)
        .number(static_cast<uint8_t>(settings.analysis))
        .raw(detection.data(), detection.size())
        .take();
}

Settings decodeSettings(const security::Bytes& bytes) {
    link::ByteReader reader(bytes);
    Settings settings;
    if (reader.number<uint8_t>() != kVersion) return {};
    settings.armed = reader.number<uint8_t>() != 0;
    settings.frontCamera = reader.number<uint8_t>() != 0;
    settings.stream = choiceOf(reader.number<uint8_t>(), StreamQuality::Sharp);
    settings.video = choiceOf(reader.number<uint8_t>(), VideoQuality::Large);
    settings.storageLimitMb = std::clamp(reader.number<uint16_t>(), kLeastStorage, kMostStorage);
    settings.analysis = choiceOf(reader.number<uint8_t>(), AnalysisBy::PhoneOnly);
    security::Bytes detection(link::encode(vision::DetectionSettings{}).size());
    reader.raw(detection.data(), detection.size());
    if (!reader.finished()) return {};
    settings.detection = link::decodeSettings(detection).value_or(vision::DetectionSettings{});
    return settings;
}

}  // namespace vigil::storage
