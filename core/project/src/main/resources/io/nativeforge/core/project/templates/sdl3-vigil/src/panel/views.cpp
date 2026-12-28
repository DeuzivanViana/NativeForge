#include "panel/views.h"

#include <charconv>
#include <cmath>
#include <optional>

#include "base/clock.h"
#include "base/json.h"
#include "vision/names.h"

namespace vigil::panel {
namespace {

constexpr size_t kJournalLines = 200;

void write(Json& json, const vision::Detection& found) {
    json.beginObject()
        .field("kind", vision::nameOf(found.kind))
        .field("confidence", found.confidence)
        .field("x", found.area.x)
        .field("y", found.area.y)
        .field("width", found.area.width)
        .field("height", found.area.height)
        .endObject();
}

void write(Json& json, const storage::Settings& settings) {
    json.beginObject()
        .field("armed", settings.armed)
        .field("front", settings.frontCamera)
        .field("stream", static_cast<int>(settings.stream))
        .field("video", static_cast<int>(settings.video))
        .field("sensitivity", static_cast<int>(settings.detection.sensitivity))
        .field("kinds", settings.detection.kinds)
        .field("quiet", settings.detection.quietSeconds)
        .field("storage", settings.storageLimitMb)
        .field("analysis", static_cast<int>(settings.analysis))
        .endObject();
}

void write(Json& json, const watch::DeviceStatus& device) {
    json.beginObject().field("connected", device.connected);
    if (device.connected) {
        json.field("name", device.name)
            .field("address", device.address)
            .field("since", device.since)
            .field("mostPixels", device.mostPixels)
            .field("freeMemory", device.health.freeMemory)
            .field("signal", device.health.signal)
            .field("heat", vision::nameOf(device.health.heat));
    }
    json.endObject();
}

void write(Json& json, const vision::Verdict& verdict) {
    const vision::Analysis& analysis = verdict.analysis;
    json.beginObject()
        .field("learning", analysis.learning)
        .field("activity", analysis.activity)
        .field("brightness", analysis.brightness)
        .field("noise", analysis.noise)
        .field("alarm", verdict.alarm.active)
        .field("kind", vision::nameOf(verdict.alarm.kind))
        .field("confidence", verdict.alarm.confidence);
    json.endObject();
}

template <typename Number>
std::optional<Number> numberIn(const std::string& text, Number least, Number most) {
    Number value{};
    const auto [end, problem] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (problem != std::errc() || end != text.data() + text.size() || value < least || value > most) return std::nullopt;
    return value;
}

}  // namespace

std::string detectionsView(const watch::Guard& guard) {
    const vision::Analysis analysis = guard.status().verdict.analysis;
    Json json;
    json.beginArray();
    for (int i = 0; i < analysis.count; i++) write(json, analysis.detections[static_cast<size_t>(i)]);
    return json.endArray().text();
}

std::string statusView(const watch::Guard& guard, const storage::ClipStore& clips, const watch::PairingDesk& pairing) {
    const watch::GuardStatus status = guard.status();
    const auto recordings = clips.list();
    Json json;
    json.beginObject()
        .field("time", wallSeconds())
        .field("since", status.watchingSince)
        .field("cameraWorks", status.cameraWorks)
        .field("camera", status.camera)
        .field("recording", status.recording)
        .field("byDevice", status.byDevice)
        .field("paired", pairing.isPaired())
        .field("pairingOpen", pairing.secondsLeft(wallSeconds()) > 0)
        .field("width", status.analysedSize.width)
        .field("height", status.analysedSize.height)
        .field("rate", static_cast<int>(std::lround(status.framesPerSecond * 10)))  // tenths
        .field("roundTrip", status.roundTrip)
        .field("analysisTime", status.analysisTime)
        .field("frames", status.framesAnalysed)
        .field("clips", recordings.size())
        .field("newestClip", recordings.empty() ? std::string() : recordings.front().id)
        .field("storageUsed", clips.usedBytes());
    write(json.key("settings"), status.settings);
    write(json.key("device"), status.device);
    write(json.key("verdict"), status.verdict);
    return json.endObject().text();
}

std::string activityView(const watch::Guard& guard) {
    Json json;
    json.beginObject().field("columns", watch::HeatMap::kColumns).field("rows", watch::HeatMap::kRows).field("now", wallSeconds() * 1000);
    json.key("cells").beginArray();
    for (const uint32_t cell : guard.heatMap()) json.value(cell);
    json.endArray().key("points").beginArray();
    for (const watch::ActivityPoint& point : guard.history()) {
        json.beginArray().value(point.time).value(point.activity).value(vision::nameOf(point.kind)).endArray();
    }
    return json.endArray().endObject().text();
}

std::string clipsView(const storage::ClipStore& clips) {
    Json json;
    json.beginArray();
    for (const storage::ClipInfo& clip : clips.list()) {
        json.beginObject()
            .field("id", clip.id)
            .field("time", clip.startedAt)
            .field("kind", vision::nameOf(clip.kind))
            .field("confidence", clip.confidence)
            .field("duration", clip.duration)
            .field("size", clip.videoSize)
            .field("interrupted", clip.interrupted)
            .endObject();
    }
    return json.endArray().text();
}

std::string journalView(const storage::Journal& journal) {
    static constexpr const char* kTopics[storage::kTopics] = {"system", "alarm", "device", "security"};
    Json json;
    json.beginArray();
    for (const storage::JournalEntry& entry : journal.latest(kJournalLines)) {
        json.beginObject().field("time", entry.time).field("topic", kTopics[static_cast<size_t>(entry.topic)]).field("text", entry.text).endObject();
    }
    return json.endArray().text();
}

std::string sessionsView(const security::AccessControl& access, const security::Session& current) {
    Json json;
    json.beginArray();
    for (const security::Session& session : access.sessions(wallSeconds())) {
        json.beginObject()
            .field("address", session.address)
            .field("created", session.created)
            .field("lastUsed", session.lastUsed)
            .field("trusted", session.trusted)
            .field("current", session.tokenHash == current.tokenHash)
            .endObject();
    }
    return json.endArray().text();
}

std::string pairingView(const watch::PairingDesk& pairing) {
    const int64_t now = wallSeconds();
    return Json().beginObject().field("line", pairing.line(now)).field("secondsLeft", pairing.secondsLeft(now)).endObject().text();
}

bool applyForm(const net::Fields& form, storage::Settings& settings) {
    storage::Settings changed = settings;
    for (const auto& [name, text] : form) {
        const auto value = numberIn<int>(text, 0, 32 * 1024);
        if (!value) return false;
        const int number = *value;
        if (name == "armed" && number <= 1) changed.armed = number == 1;
        else if (name == "front" && number <= 1) changed.frontCamera = number == 1;
        else if (name == "stream" && number < storage::kStreamQualities) changed.stream = static_cast<storage::StreamQuality>(number);
        else if (name == "video" && number < storage::kVideoQualities) changed.video = static_cast<storage::VideoQuality>(number);
        else if (name == "sensitivity" && number <= static_cast<int>(vision::Sensitivity::High)) changed.detection.sensitivity = static_cast<vision::Sensitivity>(number);
        else if (name == "kinds" && (number & ~vision::kEveryKind) == 0) changed.detection.kinds = static_cast<uint8_t>(number);
        else if (name == "quiet" && number >= 2 && number <= 60) changed.detection.quietSeconds = static_cast<uint8_t>(number);
        else if (name == "storage" && number >= 128) changed.storageLimitMb = static_cast<uint16_t>(number);
        else if (name == "analysis" && number <= 1) changed.analysis = static_cast<storage::AnalysisBy>(number);
        else return false;
    }
    settings = changed;
    return true;
}

}  // namespace vigil::panel
