#pragma once

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "base/files.h"
#include "samples.h"
#include "studio/tools.h"
#include "studio/worker.h"

// A phone without screen, codecs, loudspeaker or microphone, for what is above them.
namespace fakes {

using namespace kortavo;

// A folder that is gone after the test.
class TemporaryFolder {
public:
    TemporaryFolder() {
        static int count = 0;
        path_ = (std::filesystem::temp_directory_path() / ("kortavo-test-" + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id())) + '-' + std::to_string(count++))).string();
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    ~TemporaryFolder() { std::filesystem::remove_all(path_); }
    const std::string& path() const { return path_; }

private:
    std::string path_;
};

// Paints nothing, and counts.
class CountingPainter final : public render::FramePainter {
public:
    explicit CountingPainter(std::atomic<int>& painted) : painted_(painted) {}
    void paint(const render::FramePlan&, media::FrameProvider&, int, int) override { painted_++; }
    unsigned texture() const override { return 1; }
    void copyTo(unsigned, int, int) override {}
    Pixels copy(int width, int height) override { return Pixels::blank(width, height); }
    const std::vector<render::Outline>& outlines() const override { return outlines_; }

private:
    std::atomic<int>& painted_;
    std::vector<render::Outline> outlines_;
};

class GrayOffscreen final : public engine::OffscreenPainter {
public:
    Pixels paint(const render::FramePlan&, media::FrameProvider&, int width, int height) override { return Pixels::blank(width, height); }
};

class FakeGraphics final : public engine::Graphics {
public:
    std::atomic<int> painted{0};
    std::unique_ptr<render::FramePainter> makePainter() override { return std::make_unique<CountingPainter>(painted); }
    std::unique_ptr<engine::OffscreenPainter> makeOffscreen() override { return std::make_unique<GrayOffscreen>(); }
    std::string name() const override { return "Test chip"; }
};

// What a movie was made of.
struct Written {
    std::vector<Micros> pictures;
    size_t soundFrames = 0;
    float loudest = 0;
    bool finished = false;
};

class FakeWriter final : public media::MovieWriter {
public:
    FakeWriter(std::string path, Written& written, int failAt) : path_(std::move(path)), written_(written), failAt_(failAt) { (void)files::write(path_, "unfinished"); }
    unsigned beginFrame() override { return 0; }
    Status endFrame(Micros time) override {
        written_.pictures.push_back(time);
        return static_cast<int>(written_.pictures.size()) == failAt_ ? Status::failure("The disk is full") : Status::success();
    }
    Status addSound(const float* samples, size_t frames) override {
        written_.soundFrames += frames;
        for (size_t i = 0; i < frames * 2; i++) written_.loudest = std::max(written_.loudest, std::abs(samples[i]));
        return Status::success();
    }
    Status finish() override {
        written_.finished = true;
        return Status::success();
    }

private:
    std::string path_;
    Written& written_;
    int failAt_;
};

class FakeWriters final : public media::MovieWriterFactory {
public:
    Written written;
    int failAt = 0;  // the picture that cannot be written
    std::unique_ptr<media::MovieWriter> create(const std::string& path, const media::MovieFormat&, Status&) override {
        return std::make_unique<FakeWriter>(path, written, failAt);
    }
    std::string encoderName(media::VideoCodec) override { return "a test"; }
};

// A phone nobody can hear.
class SilentOutput final : public engine::AudioOutput {
public:
    bool start(std::function<void(float*, size_t)>) override { return false; }
    void stop() override {}
    Micros latency() const override { return 0; }
};

class NoRecorder final : public engine::SoundRecorder {
public:
    void start(const std::string&, std::function<void(const Status&)> started) override { started(Status::failure("No microphone")); }
    Status stop() override { return Status::success(); }
    float level() const override { return 0; }
};

class FakePhone final : public studio::Phone {
public:
    std::vector<studio::PickedFile> choice;  // what the user picks
    std::string copied, page;
    std::string served = "lmgg and more";  // what a download brings
    bool bars = false;
    std::string shared, saved;               // the contents of the last ones

    void pick(studio::PickKind, bool, std::function<void(std::vector<studio::PickedFile>)> picked) override {
        if (!choice.empty()) picked(choice);
    }
    Status copy(const std::string& source, const std::string& path, Progress&) override { return files::write(path, source); }
    Status publish(const std::string&, Progress&, std::string& place) override {
        place = "Gallery";
        return Status::success();
    }
    Status saveAs(const std::string& path) override {
        saved = files::read(path).value_or("");
        return Status::success();
    }
    Status share(const std::string& path) override {
        shared = path;
        return Status::success();
    }
    Status savePicture(const Pixels&, const std::string& path) override { return files::write(path, "picture"); }
    void tick() override {}
    void keepAwake(bool) override {}
    void showSystemBars(bool shown, Color) override { bars = shown; }
    bool prefersDark() const override { return true; }
    std::string clipboard() const override { return copied; }
    void setClipboard(const std::string& text) override { copied = text; }
    std::string language() const override { return "pt"; }
    Status download(const std::string& address, const std::string& path, Progress&) override {
        page = address;
        return files::write(path, served);
    }
    Status openPage(const std::string& address) override {
        page = address;
        return Status::success();
    }
};

struct Device {
    TemporaryFolder folder;
    samples::FakeLibrary library;
    FakeWriters writers;
    FakeGraphics graphics;
    SilentOutput output;
    NoRecorder recorder;
    storage::ProjectStore store{folder.path()};
    FakePhone phone;
    storage::PreferencesFile preferences{files::join(folder.path(), "preferences.json")};

    studio::Tools tools(captions::Transcribers transcribers = {}) {
        return {library, writers, graphics, output, recorder, store, phone, preferences, std::move(transcribers), [] {}};
    }
};

// Until all work is done.
inline void finish(studio::Worker& worker) {
    worker.update();
    while (worker.busy()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        worker.update();
    }
}

}  // namespace fakes
