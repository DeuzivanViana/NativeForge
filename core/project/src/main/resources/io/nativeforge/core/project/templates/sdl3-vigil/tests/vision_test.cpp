// The detector on a drawn room: who walks by, a lamp, a covered lens, and nothing at all.
#include <set>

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
