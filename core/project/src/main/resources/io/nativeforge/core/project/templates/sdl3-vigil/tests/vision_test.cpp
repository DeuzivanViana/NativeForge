// The detector on a drawn room: who walks by, a lamp, a covered lens, and nothing at all.
#include <algorithm>
#include <set>
#include <vector>

#include "check.h"
#include "media/picture.h"
#include "vision/watcher.h"
#include "watch/drawn_camera.h"

using namespace vigil;
using vision::Kind;

namespace {

constexpr int64_t kStep = 100;  // milliseconds

// What the watcher reports between two moments of the drawn story, having seen everything before.
std::set<Kind> seenBetween(int64_t from, int64_t to, const vision::DetectionSettings& settings = {}, bool* alarm = nullptr) {
    watch::DrawnCamera camera;
    vision::Watcher watcher;
    watcher.configure(settings);
    camera.start({});
    std::set<Kind> seen;
    for (int64_t time = 0; time < to; time += kStep) {
        camera.draw(time);
        const media::GrayPicture picture = toGray(camera.image(), 0, {320, 240});
        const vision::Verdict verdict = watcher.look({picture.pixels.data(), 320, 240}, static_cast<uint32_t>(time));
        if (time < from) continue;
        seen.insert(verdict.analysis.strongest().kind);
        if (alarm != nullptr) *alarm = *alarm || verdict.alarm.active;
    }
    return seen;
}

}  // namespace

TEST(anEmptyRoomIsQuiet) {
    bool alarm = false;
    CHECK(seenBetween(0, 11'000, {}, &alarm) == std::set{Kind::None});
    CHECK(!alarm);
}

TEST(somebodyWalkingByIsAPerson) { CHECK(seenBetween(14'000, 22'000).contains(Kind::Person)); }

TEST(aLampIsLightAndNobody) {
    const auto seen = seenBetween(33'000, 40'000);
    CHECK(seen.contains(Kind::Light));
    CHECK(!seen.contains(Kind::Person));
}

TEST(aCoveredLensIsTampering) { CHECK(seenBetween(50'000, 53'000).contains(Kind::Tamper)); }

TEST(onlyTheChosenKindsRaiseTheAlarm) {
    vision::DetectionSettings settings;
    settings.kinds = bitOf(Kind::Person);
    bool alarm = false;
    CHECK(seenBetween(33'000, 40'000, settings, &alarm).contains(Kind::Light));
    CHECK(!alarm);
}

namespace {

// Somebody's shadow, soft and faint, passes behind a hole that is all the camera sees. Returns for how long the alarm was on
// before it came and since.
struct AlarmTime {
    int64_t before = 0, since = 0;
};
AlarmTime shadowBehindHole(vision::Sensitivity sensitivity, bool stays) {
    constexpr int kWidth = 320, kHeight = 240, kHole = 25;
    constexpr int64_t kComes = 10'000, kEnd = 60'000;
    vision::Watcher watcher;
    watcher.configure({.sensitivity = sensitivity});
    std::vector<uint8_t> pixels(kWidth * kHeight);
    uint32_t noise = 1;
    AlarmTime alarm;
    for (int64_t time = 0; time < kEnd; time += kStep) {
        const float edge = static_cast<float>(time - kComes) * 0.05f + kWidth / 2 - kHole;
        for (int y = 0; y < kHeight; y++) {
            for (int x = 0; x < kWidth; x++) {
                const int fromX = x - kWidth / 2, fromY = y - kHeight / 2;
                float light = fromX * fromX + fromY * fromY < kHole * kHole ? 130 : 10;
                const float inside = std::clamp((edge - static_cast<float>(x)) / 20, 0.0f, 1.0f);
                const float gone = stays ? 0 : std::clamp((edge - 80 - static_cast<float>(x)) / 20, 0.0f, 1.0f);
                if (time >= kComes) light *= 1 - 0.1f * (inside - gone);
                noise = noise * 1664525 + 1013904223;
                pixels[static_cast<size_t>(y * kWidth + x)] = static_cast<uint8_t>(light + static_cast<float>(noise >> 24) / 32 - 4);
            }
        }
        const bool active = watcher.look({pixels.data(), kWidth, kHeight}, static_cast<uint32_t>(time)).alarm.active;
        (time < kComes ? alarm.before : alarm.since) += active ? kStep : 0;
    }
    return alarm;
}

}  // namespace

TEST(onlyMaxSeesFaintShadowsThroughAHole) {
    CHECK(shadowBehindHole(vision::Sensitivity::High, false).since == 0);
    const AlarmTime alarm = shadowBehindHole(vision::Sensitivity::Max, false);
    CHECK(alarm.before == 0);
    CHECK(alarm.since > 0);
}

TEST(aShadowThatStaysIsForgotten) {
    const AlarmTime alarm = shadowBehindHole(vision::Sensitivity::Max, true);
    CHECK(alarm.since > 0);
    CHECK(alarm.since < 30'000);
}

TEST(anEmptyRoomIsQuietWithMax) {
    bool alarm = false;
    seenBetween(0, 11'000, {.sensitivity = vision::Sensitivity::Max}, &alarm);
    CHECK(!alarm);
}
