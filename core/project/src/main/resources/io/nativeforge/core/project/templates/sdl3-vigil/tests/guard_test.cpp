// The phone on its own: it has to notice, record and end a recording without any ESP32.
#include "check.h"
#include "storage/clip_store.h"
#include "support.h"
#include "watch/drawn_camera.h"
#include "watch/guard.h"

using namespace vigil;

namespace {

// The drawn room, beginning just before somebody walks in.
class ImpatientCamera final : public watch::Camera {
public:
    bool start(const watch::CameraRequest&) override { return true; }
    void stop() override {}
    bool isWorking() const override { return true; }
    bool nextFrame(watch::CameraFrame& frame) override {
        scene_.draw(time_ += 100);  // the story runs as fast as the analysis
        frame.image = scene_.image();
        return true;
    }
    void drainVideo(const std::function<void(media::VideoSample)>&) override {}
    const media::VideoFormat& videoFormat() const override { return format_; }
    std::string description() const override { return "test"; }

private:
    watch::DrawnCamera scene_;
    media::VideoFormat format_;
    int64_t time_ = 9'000;
};

struct Watch {
    explicit Watch(const storage::Settings& settings)
        : clips(folder.file("clips"), key, 1 << 30), journal(storage::SealedFile(folder.file("journal"), key)),
          guard(camera, clips, journal, settings, [](const storage::Settings&) {}) {
        guard.start();
    }

    support::TemporaryFolder folder;
    security::Key key = security::randomArray<security::Key>();
    ImpatientCamera camera;
    storage::ClipStore clips;
    storage::Journal journal;
    watch::Guard guard;
};

}  // namespace

TEST(thePhoneAloneNoticesAndRecords) {
    storage::Settings settings;
    settings.analysis = storage::AnalysisBy::PhoneOnly;
    Watch watch(settings);
    CHECK(support::eventually([&] { return watch.guard.status().recording; }));
    CHECK(!watch.guard.status().byDevice);
    settings.armed = false;
    watch.guard.change(settings, "in the test");
    CHECK(support::eventually([&] { return watch.clips.list().size() == 1; }));
    CHECK(watch.guard.livePicture() != nullptr && watch.guard.analysedPicture() != nullptr);
}

TEST(aDisarmedCameraWatchesButRecordsNothing) {
    storage::Settings settings;
    settings.armed = false;
    Watch watch(settings);
    CHECK(support::eventually([&] { return watch.guard.status().verdict.alarm.active; }));
    watch.guard.stop();
    CHECK(!watch.guard.status().recording);
    CHECK(watch.clips.list().empty());
}
