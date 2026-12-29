#include "captions/speech_finder.h"
#include "check.h"
#include "engine/asset_previews.h"
#include "engine/exact_frames.h"
#include "engine/exporter.h"
#include "engine/light_copies.h"
#include "engine/preview_frames.h"
#include "engine/transcription.h"
#include "fakes.h"

using namespace kortavo;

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

// The preview at a time, until the right picture is there. Null when it does not come.
media::FramePtr lookAt(engine::PreviewFrames& frames, const timeline::Project& project, Micros time, timeline::ClipId clip) {
    for (int i = 0; i < 2000; i++) {
        frames.request(project, render::planFrame(project, time), {});
        if (frames.settled()) return frames.frame(clip, timeline::AssetId::None, time);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return nullptr;
}

}  // namespace

TEST(a_split_clip_keeps_its_picture_and_its_decoder) {
    samples::FakeLibrary library;
    samples::ThreeClips movie;
    engine::PreviewFrames frames(library, {});
    CHECK(lookAt(frames, movie.project, 4 * kSecond, movie.a) != nullptr);
    timeline::ClipId right = timeline::ClipId::None;
    CHECK(edit::split(movie.project, movie.a, 4 * kSecond, &right).ok());
    // At once, without waiting for any thread.
    frames.request(movie.project, render::planFrame(movie.project, 4 * kSecond), {});
    CHECK(frames.frame(right, timeline::AssetId::None, 4 * kSecond) != nullptr);
    CHECK_EQ(1, library.videosOpened.load());
}

TEST(a_video_in_many_pieces_needs_few_decoders) {
    samples::FakeLibrary library;
    samples::ThreeClips movie;
    engine::PreviewFrames frames(library, {});
    for (int i = 1; i < 30; i++) (void)edit::split(movie.project, movie.project.clipAt(movie.project.main(), i * kSecond)->id, i * kSecond);
    for (int i = 0; i < 30; i++) {
        const Micros time = i * kSecond + kSecond / 2;
        const auto frame = lookAt(frames, movie.project, time, movie.project.clipAt(movie.project.main(), time)->id);
        CHECK(frame != nullptr && frame->time == time % (10 * kSecond));
    }
    CHECK_EQ(1, library.videosOpened.load());
}

TEST(a_decoder_that_was_busy_is_asked_again) {
    samples::FakeLibrary library;
    const samples::ThreeClips movie;
    library.refusals = 2;
    engine::PreviewFrames frames(library, {});
    CHECK(lookAt(frames, movie.project, kSecond, movie.a) != nullptr);
}

TEST(a_decoder_that_stops_is_replaced_and_the_preview_goes_on) {
    samples::FakeLibrary library;
    const samples::ThreeClips movie;
    engine::PreviewFrames frames(library, {});
    CHECK(lookAt(frames, movie.project, 0, movie.a) != nullptr);
    library.failures = 2;
    for (int i = 1; i <= 5; i++) {
        const auto frame = lookAt(frames, movie.project, i * kSecond / 10, movie.a);
        CHECK(frame != nullptr && frame->time == i * kSecond / 10);
    }
    CHECK_EQ(3, library.videosOpened.load());
}

// The times of all pictures that are seen on the way to one that was asked for.
std::vector<Micros> seenOnTheWay(bool playing) {
    samples::FakeLibrary library;
    library.struggles = true;
    const samples::ThreeClips movie;
    engine::PreviewFrames frames(library, {});
    frames.setPlaying(playing);
    std::vector<Micros> seen;
    for (int i = 0; i < 20'000; i++) {
        frames.request(movie.project, render::planFrame(movie.project, 19 * kSecond / 10), {});
        const bool settled = frames.settled();
        const auto frame = frames.frame(movie.a, timeline::AssetId::None, 0);
        if (frame && (seen.empty() || seen.back() != frame->time)) seen.push_back(frame->time);
        if (settled) break;
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    return seen;
}

TEST(a_slow_decoder_does_not_play_the_way_to_where_a_finger_stopped) {
    const std::vector<Micros> seen = seenOnTheWay(false);
    CHECK(seen.size() <= 2);  // a rough one at once, and the right one
    CHECK_EQ(19 * kSecond / 10, seen.back());
}

TEST(a_slow_decoder_still_moves_while_the_movie_plays) {
    CHECK(seenOnTheWay(true).size() > 4);
}

TEST(an_export_goes_on_with_another_decoder) {
    fakes::Device device;
    device.library.failures = 1;
    const samples::ThreeClips movie;
    engine::ExactFrames exact(device.library, movie.project);
    CHECK(exact.frame(movie.a, movie.project.assets.front().id, kSecond) != nullptr);
    CHECK(!exact.missedOne());
}

TEST(large_videos_get_a_light_copy_that_only_the_preview_reads) {
    fakes::Device device;
    const std::string folder = files::join(device.folder.path(), "previews");
    std::atomic<int> ready{0};
    engine::LightCopies copies({device.library, device.writers, device.graphics}, folder, [&] { ready++; });
    const auto wait = [&] {
        for (int i = 0; i < 5000 && ready == 0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    };
    timeline::Asset large = samples::video("large.mp4", kSecond), small = samples::video("small.mp4", kSecond);
    small.width = 1280;
    small.height = 720;

    CHECK_EQ(large.path, copies.fileOf(large));  // not wanted yet
    copies.want(engine::LightCopies::Wanted::ForLargeOnes);
    copies.hold(true);
    CHECK_EQ(small.path, copies.fileOf(small));
    CHECK_EQ(large.path, copies.fileOf(large));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK_EQ(0, ready.load());  // the movie plays
    copies.hold(false);
    wait();
    CHECK_EQ(1, ready.load());
    CHECK(files::exists(copies.fileOf(large)));
    CHECK(copies.fileOf(large).starts_with(folder));
    CHECK_EQ(size_t{30}, device.writers.written.pictures.size());
    copies.want(engine::LightCopies::Wanted::None);
    CHECK_EQ(large.path, copies.fileOf(large));
}

TEST(a_copy_that_was_stopped_or_failed_leaves_the_original) {
    fakes::Device device;
    device.library.slowMs = 5;
    engine::LightCopies copies({device.library, device.writers, device.graphics}, files::join(device.folder.path(), "previews"), {});
    copies.want(engine::LightCopies::Wanted::ForAll);
    const timeline::Asset large = samples::video("large.mp4");
    CHECK_EQ(large.path, copies.fileOf(large));
    copies.stop();
    CHECK(!copies.progress());
    device.writers.failAt = 3;
    for (int i = 0; i < 300; i++) {
        CHECK_EQ(large.path, copies.fileOf(large));
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(!copies.progress());  // and is not tried for ever
}

TEST(asking_for_pictures_never_waits_for_a_decoder) {
    samples::FakeLibrary library;
    library.slowMs = 60;
    timeline::Project project;
    for (int i = 0; i < 12; i++) edit::addMedia(project, edit::addAsset(project, samples::video("video " + std::to_string(i) + ".mp4", kSecond)), i * kSecond);
    engine::PreviewFrames frames(library, {});
    double longest = 0;
    for (int i = 0; i < 12; i++) {
        const auto begin = std::chrono::steady_clock::now();
        frames.request(project, render::planFrame(project, i * kSecond + 1), {});
        longest = std::max(longest, std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(longest < 0.04);
}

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

TEST(thumbnails_come_back_from_the_disk) {
    fakes::Device device;
    const std::string folder = files::join(device.folder.path(), "previews");
    timeline::Asset asset = samples::video();
    asset.id = timeline::AssetId{7};
    const auto waitFor = [](const auto& ask) {
        for (int i = 0; i < 2000 && !ask(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return ask() != nullptr;
    };
    {
        engine::PreviewCache cache(folder);
        Pixels red = Pixels::blank(20, 10);
        for (size_t i = 0; i < red.rgba.size(); i += 4) red.rgba[i] = 255;
        cache.add(asset, 3 * kSecond, red);
    }
    engine::AssetPreviews previews(device.library, device.graphics, folder, {});
    CHECK(waitFor([&] { return previews.thumbnail(asset, 3 * kSecond); }));
    CHECK_EQ(0, device.library.videosOpened.load());
    const auto kept = previews.thumbnail(asset, 3 * kSecond);
    CHECK(kept->width == 20 && kept->rgba[0] == 255 && kept->rgba[1] == 0);
    // Until it is made, the nearest one stands in for another.
    CHECK(previews.thumbnail(asset, 5 * kSecond) != nullptr);
    CHECK(waitFor([&] { return previews.waveform(asset); }));
    CHECK(engine::PreviewCache(folder).waveform(asset) != nullptr);
}
