// Stands in for Android's codecs on a computer: the programs ffmpeg and ffprobe do the work, through pipes. It is made for
// trying the editor out and for tests, not for speed.
#ifndef __ANDROID__

#include <GLES3/gl3.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>

#include "base/files.h"
#include "base/text.h"
#include "gl/objects.h"
#include "platform/egl_context.h"
#include "platform/image_files.h"
#include "platform/platform_media.h"

namespace kortavo::platform {
namespace {

using timeline::Asset;
using timeline::AssetKind;

constexpr int kReadRate = 30;           // frames a second asked of ffmpeg
constexpr int kReadLimit = 1280;        // pixels of the longer side
constexpr Micros kWorthASeek = 2 * kSecond;

struct PipeCloser {
    void operator()(std::FILE* pipe) const { ::pclose(pipe); }
};
using Pipe = std::unique_ptr<std::FILE, PipeCloser>;

// One argument for the shell, whatever characters it has.
std::string shellQuoted(const std::string& text) {
    std::string result = "'";
    for (const char c : text) result += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return result + "'";
}

std::string secondsText(Micros time) { return std::to_string(toSeconds(time)); }

Pipe run(const std::string& command, const char* mode) { return Pipe(::popen((command + " 2>/dev/null").c_str(), mode)); }

std::string outputOf(const std::string& command) {
    const Pipe pipe = run(command, "r");
    std::string all;
    char block[4096];
    while (pipe) {
        const size_t got = std::fread(block, 1, sizeof block, pipe.get());
        if (got == 0) break;
        all.append(block, got);
    }
    return all;
}

class PipeVideo final : public media::VideoReader {
public:
    explicit PipeVideo(const std::string& path, int width, int height) : path_(path) {
        const double scale = std::min(1.0, static_cast<double>(kReadLimit) / std::max(width, height));
        width_ = std::max(2, static_cast<int>(width * scale) / 2 * 2);
        height_ = std::max(2, static_cast<int>(height * scale) / 2 * 2);
    }

    media::FramePtr frameAt(Micros time) override {
        const int64_t wanted = (time + 2000) * kReadRate / kSecond;
        if (!pipe_ || wanted < number_ || wanted > number_ + kWorthASeek * kReadRate / kSecond) open(wanted);
        while (number_ < wanted) {
            Pixels pixels = Pixels::blank(width_, height_);
            if (!pipe_ || std::fread(pixels.rgba.data(), 1, pixels.rgba.size(), pipe_.get()) != pixels.rgba.size()) break;  // the end: the last one stays
            number_++;
            auto frame = std::make_shared<media::PixelFrame>(std::move(pixels));
            frame->time = number_ * kSecond / kReadRate;
            frame_ = std::move(frame);
        }
        return frame_;
    }

private:
    void open(int64_t number) {
        number_ = number - 1;
        pipe_ = run("ffmpeg -nostdin -ss " + secondsText(number * kSecond / kReadRate) + " -i " + shellQuoted(path_) + " -an -vf fps=" + std::to_string(kReadRate) + ",scale=" +
                        std::to_string(width_) + ":" + std::to_string(height_) + " -f rawvideo -pix_fmt rgba -",
                    "r");
    }

    std::string path_;
    int width_, height_;
    Pipe pipe_;
    int64_t number_ = -1;  // of frame_
    media::FramePtr frame_;
};

class PipeAudio final : public media::AudioReader {
public:
    explicit PipeAudio(std::string path) : path_(std::move(path)) { seek(0); }

    void seek(Micros time) override {
        pipe_ = run("ffmpeg -nostdin -ss " + secondsText(time) + " -i " + shellQuoted(path_) + " -vn -f f32le -ac 2 -ar " + std::to_string(media::kSampleRate) + " -", "r");
    }
    size_t read(float* samples, size_t frames) override { return pipe_ ? std::fread(samples, sizeof(float) * 2, frames, pipe_.get()) : 0; }

private:
    std::string path_;
    Pipe pipe_;
};

class DesktopLibrary final : public media::MediaLibrary {
public:
    Status probe(const std::string& path, Asset& asset) override {
        std::map<std::string, std::string> video, all;
        bool hasVideo = false, hasAudio = false, turned = false;
        std::string kind;
        for (const std::string& line : linesOf(outputOf("ffprobe -v error -show_entries stream=codec_type,codec_name,width,height:stream_side_data=rotation:format=duration,format_name -of default=nw=1 " + shellQuoted(path)))) {
            const size_t equals = line.find('=');
            if (equals == std::string::npos) continue;
            const std::string key = line.substr(0, equals), value = line.substr(equals + 1);
            if (key == "codec_type") kind = value;
            if (key == "codec_type" && value == "audio") hasAudio = true;
            if (key == "width" && !hasVideo) hasVideo = true, asset.width = std::atoi(value.c_str());
            if (key == "height" && asset.height == 0) asset.height = std::atoi(value.c_str());
            if (key == "rotation") turned = std::abs(std::atoi(value.c_str())) % 180 == 90;
            all[key] = value;
        }
        const std::string& format = all["format_name"];
        asset.path = path;
        asset.hasAudio = hasAudio;
        if (hasVideo && (format.find("image2") != std::string::npos || format.find("_pipe") != std::string::npos)) {
            const media::FramePtr image = loadImage(path);
            if (!image) return Status::failure("This picture cannot be read");
            asset.kind = AssetKind::Image;
            asset.width = image->shownWidth();
            asset.height = image->shownHeight();
            return Status::success();
        }
        if (!hasVideo && !hasAudio) return Status::failure("This is no video, picture or sound that can be read");
        if (turned) std::swap(asset.width, asset.height);
        asset.kind = hasVideo ? AssetKind::Video : AssetKind::Audio;
        asset.duration = fromSeconds(std::atof(all["duration"].c_str()));
        return asset.duration > 0 ? Status::success() : Status::failure("This file has no length");
    }

    std::unique_ptr<media::VideoReader> openVideo(const std::string& path) override {
        Asset asset;
        if (!probe(path, asset).ok()) return nullptr;
        return std::make_unique<PipeVideo>(path, asset.width, asset.height);
    }
    std::unique_ptr<media::AudioReader> openAudio(const std::string& path) override { return std::make_unique<PipeAudio>(path); }
    media::FramePtr loadImage(const std::string& path) override { return platform::loadImage(path); }
};

class PipeWriter final : public media::MovieWriter {
public:
    PipeWriter(std::string path, const media::MovieFormat& format, std::unique_ptr<EglContext> context)
        : path_(std::move(path)), format_(format), context_(std::move(context)), target_(format.width, format.height), pixels_(Pixels::blank(format.width, format.height)),
          sound_(path_ + ".pcm", std::ios::binary) {
        const std::string codec = format.codec == media::VideoCodec::Hevc ? "libx265 -tag:v hvc1" : "libx264";
        video_ = run("ffmpeg -y -f rawvideo -pix_fmt rgba -s " + std::to_string(format.width) + "x" + std::to_string(format.height) + " -r " + std::to_string(format.framesPerSecond) +
                         " -i - -vf vflip -pix_fmt yuv420p -c:v " + codec + (format.everyFrameWhole ? " -g 1" : "") + " -preset veryfast -b:v " + std::to_string(format.videoBitRate) + " " + shellQuoted(path_ + ".mp4") + " >/dev/null",
                     "w");
    }
    ~PipeWriter() override {
        video_.reset();
        std::remove((path_ + ".mp4").c_str());
        std::remove((path_ + ".pcm").c_str());
    }

    unsigned beginFrame() override { return target_.framebuffer(); }

    Status endFrame(Micros) override {
        glBindFramebuffer(GL_FRAMEBUFFER, target_.framebuffer());
        glReadPixels(0, 0, format_.width, format_.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels_.rgba.data());
        const bool written = video_ && std::fwrite(pixels_.rgba.data(), 1, pixels_.rgba.size(), video_.get()) == pixels_.rgba.size();
        return written ? Status::success() : Status::failure("ffmpeg stopped: is it installed?");
    }

    Status addSound(const float* samples, size_t frames) override {
        sound_.write(reinterpret_cast<const char*>(samples), static_cast<std::streamsize>(frames * 2 * sizeof(float)));
        return sound_ ? Status::success() : Status::failure("The storage is full");
    }

    Status finish() override {
        video_.reset();
        sound_.close();
        const std::string command = "ffmpeg -nostdin -y -i " + shellQuoted(path_ + ".mp4") + " -f f32le -ac 2 -ar " + std::to_string(media::kSampleRate) + " -i " + shellQuoted(path_ + ".pcm") +
                                    " -c:v copy -c:a aac -b:a " + std::to_string(format_.audioBitRate) + " -movflags +faststart " + shellQuoted(path_) + " 2>/dev/null";
        return std::system(command.c_str()) == 0 ? Status::success() : Status::failure("ffmpeg could not write the movie");
    }

private:
    std::string path_;
    media::MovieFormat format_;
    std::unique_ptr<EglContext> context_;
    gl::Target target_;
    Pixels pixels_;
    std::ofstream sound_;
    Pipe video_;
};

class DesktopWriters final : public media::MovieWriterFactory {
public:
    std::unique_ptr<media::MovieWriter> create(const std::string& path, const media::MovieFormat& format, Status& status) override {
        std::unique_ptr<EglContext> context = EglContext::create();
        if (!context) {
            status = Status::failure("There is no OpenGL ES 3 to draw with");
            return nullptr;
        }
        return std::make_unique<PipeWriter>(path, format, std::move(context));
    }
    std::string encoderName(media::VideoCodec) override { return "ffmpeg"; }
};

}  // namespace

std::unique_ptr<media::MediaLibrary> makeMediaLibrary() { return std::make_unique<DesktopLibrary>(); }
std::unique_ptr<media::MovieWriterFactory> makeMovieWriters() { return std::make_unique<DesktopWriters>(); }

}  // namespace kortavo::platform

#endif
