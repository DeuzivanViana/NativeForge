#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

#include "base/files.h"
#include "edit/operations.h"
#include "media/media_library.h"

// Projects and files that tests share.
namespace samples {

using namespace kortavo;

inline timeline::Asset video(const std::string& path = "video.mp4", Micros duration = 10 * kSecond, bool sound = true) {
    return {timeline::AssetId::None, timeline::AssetKind::Video, path, path, duration, 1920, 1080, sound};
}
inline timeline::Asset music(Micros duration = 60 * kSecond) {
    return {timeline::AssetId::None, timeline::AssetKind::Audio, "music.mp3", "music.mp3", duration, 0, 0, true};
}

// Three videos of 10 s each on the main track.
struct ThreeClips {
    timeline::Project project;
    timeline::ClipId a, b, c;

    ThreeClips() {
        const auto file = edit::addAsset(project, video());
        a = edit::insertIntoMain(project, file, 0);
        b = edit::insertIntoMain(project, file, 100 * kSecond);
        c = edit::insertIntoMain(project, file, 100 * kSecond);
    }
};

// A tone of 440 Hz at half the loudness, on both channels.
class ToneReader final : public media::AudioReader {
public:
    explicit ToneReader(Micros duration) : end_(media::timeToSamples(duration)) {}

    void seek(Micros time) override { at_ = media::timeToSamples(time); }
    size_t read(float* samples, size_t frames) override {
        size_t done = 0;
        for (; done < frames && at_ < end_; done++, at_++) {
            const auto t = static_cast<double>(at_) / media::kSampleRate;
            samples[done * 2] = samples[done * 2 + 1] = static_cast<float>(0.5 * std::sin(2 * std::numbers::pi * 440 * t));
        }
        return done;
    }

private:
    int64_t at_ = 0, end_;
};

// A picture that says which moment it is.
class CountingVideo final : public media::VideoReader {
public:
    explicit CountingVideo(int slowMs = 0, std::atomic<int>* failures = nullptr) : slowMs_(slowMs), failures_(failures) {}
    media::FramePtr frameAt(Micros time) override {
        std::this_thread::sleep_for(std::chrono::milliseconds(slowMs_));
        if (failures_ != nullptr && *failures_ > 0 && time > 0) {
            --*failures_;
            return nullptr;
        }
        auto frame = std::make_shared<media::PixelFrame>(Pixels::blank(16, 9));
        frame->time = time;
        return frame;
    }

private:
    int slowMs_;
    std::atomic<int>* failures_;
};

// One of a phone that cannot keep up: it begins at a whole picture every 2 s, and gets a tenth of a second further while
// somebody is patient.
class StrugglingVideo final : public media::VideoReader {
public:
    media::FramePtr frameAt(Micros time) override { return at(time); }
    media::FramePtr frameBy(Micros time, std::chrono::milliseconds, bool& there) override {
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
        if (time < at_) at_ = time - time % (2 * kSecond);
        there = at_ + kSecond / 10 >= time;
        return at(there ? time : at_ + kSecond / 10);
    }
    media::FramePtr frameNear(Micros time) override { return at(time - time % (2 * kSecond)); }

private:
    media::FramePtr at(Micros time) {
        at_ = time;
        auto frame = std::make_shared<media::PixelFrame>(Pixels::blank(16, 9));
        frame->time = time;
        return frame;
    }

    Micros at_ = 0;
};

// "video.mp4" of "/a/b/video 2.mp4", a copy.
inline std::string originalName(const std::string& path) {
    const std::string name = files::nameOf(path);
    const size_t space = name.find(' ');
    return space == std::string::npos ? name : name.substr(0, space) + name.substr(name.find('.', space));
}

// Knows files by their name, wherever they are.
class FakeLibrary final : public media::MediaLibrary {
public:
    std::map<std::string, timeline::Asset> files;
    int opened = 0;
    std::atomic<int> videosOpened{0}, refusals{0};  // refusals: how many times no decoder is free
    std::atomic<int> failures{0};                    // how many times a decoder stops in the middle of a video
    bool struggles = false;                          // decoders cannot keep up
    int slowMs = 0;                                  // a frame takes
    std::vector<std::string> paths;                  // of the videos opened

    FakeLibrary() {
        files["video.mp4"] = video();
        files["music.mp3"] = music();
    }

    Status probe(const std::string& path, timeline::Asset& asset) override {
        const auto found = files.find(originalName(path));
        if (found == files.end()) return Status::failure("No such file");
        asset = found->second;
        return Status::success();
    }
    std::unique_ptr<media::VideoReader> openVideo(const std::string& path) override {
        if (refusals > 0) {
            refusals--;
            return nullptr;
        }
        videosOpened++;
        {
            const std::lock_guard lock(mutex_);
            paths.push_back(path);
        }
        if (struggles) return std::make_unique<StrugglingVideo>();
        return std::make_unique<CountingVideo>(slowMs, &failures);
    }
    std::unique_ptr<media::AudioReader> openAudio(const std::string& path) override {
        opened++;
        const auto found = files.find(originalName(path));
        if (found == files.end()) return nullptr;
        return std::make_unique<ToneReader>(found->second.duration);
    }
    media::FramePtr loadImage(const std::string&) override { return std::make_shared<media::PixelFrame>(Pixels::blank(8, 8)); }

private:
    std::mutex mutex_;
};

}  // namespace samples
