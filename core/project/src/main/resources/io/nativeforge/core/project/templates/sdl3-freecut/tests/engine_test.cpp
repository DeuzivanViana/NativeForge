#include "captions/speech_finder.h"
#include "check.h"
#include "engine/exporter.h"
#include "engine/transcription.h"
#include "fakes.h"

using namespace freecut;

namespace {

Status exportTo(fakes::Device& device, const timeline::Project& project, const std::string& path, Progress& progress) {
    media::MovieFormat format = engine::formatFor(project, {.shortSide = 480, .framesPerSecond = 10});
    return engine::exportMovie(project, format, path, {device.library, device.writers, device.graphics}, progress);
}

// Says one word in the middle of what it hears.
class FakeTranscriber final : public captions::Transcriber {
public:
    captions::Speech heard;
    std::string id() const override { return "fake"; }
    std::string name() const override { return "Fake"; }
    std::string description() const override { return ""; }
    bool writesText() const override { return true; }
    Status transcribe(const captions::Speech& speech, const captions::Request&, Progress&, std::vector<captions::Transcript>& found) override {
        heard = speech;
        found.push_back({"en", {{kSecond, 2 * kSecond, "hello", {}}}});
        return Status::success();
    }
};

}  // namespace

TEST(an_export_has_every_picture_and_all_the_sound) {
    fakes::Device device;
    const samples::ThreeClips movie;
    Progress progress;
    CHECK(exportTo(device, movie.project, device.folder.path() + "/movie.mp4", progress).ok());
    const fakes::Written& written = device.writers.written;
    CHECK(written.finished);
    CHECK_EQ(size_t{300}, written.pictures.size());
    CHECK_EQ(Micros{0}, written.pictures.front());
    CHECK_EQ(299 * kSecond / 10, written.pictures.back());
    CHECK_EQ(size_t{30} * media::kSampleRate, written.soundFrames);
    CHECK(written.loudest > 0.3f);
    CHECK_EQ(300, device.graphics.painted);
}

TEST(a_failed_or_cancelled_export_leaves_no_file) {
    const samples::ThreeClips movie;
    const auto exists = [](const std::string& path) { return files::read(path).has_value(); };
    {
        fakes::Device device;
        device.writers.failAt = 5;
        Progress progress;
        const std::string path = device.folder.path() + "/movie.mp4";
        CHECK_EQ(std::string("The disk is full"), exportTo(device, movie.project, path, progress).message());
        CHECK(!exists(path));
    }
    fakes::Device device;
    Progress progress;
    progress.cancel();
    const std::string path = device.folder.path() + "/movie.mp4";
    CHECK(exportTo(device, movie.project, path, progress).wasCancelled());
    CHECK(!exists(path));
}

TEST(sizes_of_an_export_are_even_and_keep_the_shape) {
    timeline::Project project;
    project.canvas.ratioWidth = 9;
    project.canvas.ratioHeight = 16;
    const media::MovieFormat format = engine::formatFor(project, {.shortSide = 1080});
    CHECK_EQ(1080, format.width);
    CHECK_EQ(1920, format.height);
    const media::MovieFormat small = engine::formatFor(project, {.shortSide = 480});
    CHECK(small.width % 2 == 0 && small.height % 2 == 0);
}

TEST(a_recognizer_hears_the_videos_at_its_own_rate) {
    fakes::Device device;
    const samples::ThreeClips movie;
    FakeTranscriber transcriber;
    Progress progress;
    std::vector<captions::Transcript> found;
    CHECK(engine::transcribe(movie.project, false, transcriber, {}, device.library, progress, found).ok());
    CHECK(std::abs(static_cast<int>(transcriber.heard.samples.size()) - 30 * captions::Speech::kRate) < captions::Speech::kRate / 10);
    CHECK_EQ(size_t{1}, found.size());
    const std::vector<captions::Cue>& cues = found.front().cues;
    CHECK_EQ(size_t{1}, cues.size());
    CHECK_EQ(std::string("hello"), cues.front().text);
    CHECK_EQ(kSecond, cues.front().start);
}

TEST(a_recognizer_does_not_hear_the_music) {
    fakes::Device device;
    timeline::Project project;
    edit::addMedia(project, edit::addAsset(project, samples::music(5 * kSecond)), 0);
    FakeTranscriber transcriber;
    Progress progress;
    std::vector<captions::Transcript> found;
    (void)engine::transcribe(project, false, transcriber, {}, device.library, progress, found);
    for (const float sample : transcriber.heard.samples) {
        if (sample == 0) continue;
        CHECK(false && "music in what the recognizer hears");
        break;
    }
}
