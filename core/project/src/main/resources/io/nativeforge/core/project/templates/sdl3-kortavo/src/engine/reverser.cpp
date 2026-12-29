#include "engine/reverser.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "audio/mixer.h"
#include "audio/wav_file.h"
#include "engine/solo.h"

namespace kortavo::engine {
namespace {

constexpr int kLargestSide = 1080;  // of the shorter ones: more than a screen shows, and any phone can write it
constexpr double kBitsPerPixel = 0.32, kWholeCosts = 2.5;
constexpr int kSoundBitRate = 256'000;

// 60 for videos that have more than 45 pictures a second, 30 for the others.
int frameRateOf(media::MediaLibrary& library, const std::string& path, Micros from) {
    constexpr int kLooks = 30;
    constexpr Micros kApart = kSecond / 120;
    const std::unique_ptr<media::VideoReader> reader = library.openVideo(path);
    if (!reader) return 30;
    int pictures = 0;
    Micros last = std::numeric_limits<Micros>::min();
    for (int i = 0; i < kLooks; i++) {
        const media::FramePtr frame = reader->frameAt(from + i * kApart);
        if (frame && std::exchange(last, frame->time) != frame->time) pictures++;
    }
    return pictures * kSecond / (kLooks * kApart) > 45 ? 60 : 30;
}

media::MovieFormat formatOf(const timeline::Asset& asset, int framesPerSecond) {
    const auto even = [](double length) { return std::max(2, static_cast<int>(std::lround(length / 2)) * 2); };
    const double scale = std::min(1.0, static_cast<double>(kLargestSide) / std::max(1, std::min(asset.width, asset.height)));
    media::MovieFormat format;
    format.width = even(asset.width * scale);
    format.height = even(asset.height * scale);
    format.framesPerSecond = framesPerSecond;
    format.videoBitRate = static_cast<int>(kBitsPerPixel * format.width * format.height * 30 * std::pow(framesPerSecond / 30.0, 0.7));
    format.audioBitRate = kSoundBitRate;
    return format;
}

// Going back in an ordinary video means decoding a second of it for every picture. So a copy is made first in which each
// picture stands for itself.
Status reverseVideo(const timeline::Asset& asset, Micros from, Micros length, const std::string& path, const ExportTools& tools, Progress& progress) {
    const media::MovieFormat format = formatOf(asset, frameRateOf(tools.library, asset.path, from));
    media::MovieFormat loose = format;
    loose.everyFrameWhole = true;
    loose.videoBitRate = static_cast<int>(std::min(format.videoBitRate * kWholeCosts, 120e6));
    const std::string between = path + ".part.mp4";
    progress.beginPart(0, 0.45);
    Status status = exportMovie(soloProject(asset, from, length), loose, between, tools, progress);
    if (!status.ok()) return status;
    timeline::Asset copy = asset;
    copy.path = between;
    copy.duration = length;
    copy.width = format.width;
    copy.height = format.height;
    progress.beginPart(0.45, 1);
    status = exportMovie(soloProject(copy, 0, length), format, path, tools, progress, Direction::Backwards);
    std::remove(between.c_str());
    return status;
}

Status writeBackwards(std::FILE* file, media::AudioReader& reader, Micros from, int64_t samples, Progress& progress) {
    const std::string header = audio::wavHeader(media::kChannels, media::kSampleRate, static_cast<uint32_t>(samples * media::kChannels * 2));
    bool written = std::fwrite(header.data(), 1, header.size(), file) == header.size();
    std::vector<float> block;
    std::vector<int16_t> whole;
    for (int64_t left = samples; left > 0 && written;) {
        if (progress.cancelled()) return Status::cancelled();
        const auto count = static_cast<size_t>(std::min<int64_t>(left, media::kSampleRate));
        left -= static_cast<int64_t>(count);
        block.assign(count * 2, 0);
        reader.seek(from + media::samplesToTime(left));
        reader.read(block.data(), count);
        audio::reverse(block.data(), count);
        whole.resize(block.size());
        std::transform(block.begin(), block.end(), whole.begin(), [](float sample) { return static_cast<int16_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767)); });
        written = std::fwrite(whole.data(), sizeof(int16_t), whole.size(), file) == whole.size();
        progress.report(1 - static_cast<double>(left) / static_cast<double>(samples));
    }
    return written ? Status::success() : Status::failure("The storage is full");
}

Status reverseSound(const timeline::Asset& asset, Micros from, Micros length, const std::string& path, media::MediaLibrary& library, Progress& progress) {
    const std::unique_ptr<media::AudioReader> reader = library.openAudio(asset.path);
    if (!reader) return Status::failure("The sound of this file cannot be read");
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) return Status::failure("The file cannot be created");
    Status status = writeBackwards(file, *reader, from, media::timeToSamples(length), progress);
    if (std::fclose(file) != 0 && status.ok()) status = Status::failure("The storage is full");
    if (!status.ok()) std::remove(path.c_str());
    return status;
}

}  // namespace

Status reverse(const timeline::Asset& asset, Micros from, Micros length, const std::string& path, const ExportTools& tools, Progress& progress) {
    return asset.kind == timeline::AssetKind::Audio ? reverseSound(asset, from, length, path, tools.library, progress) : reverseVideo(asset, from, length, path, tools, progress);
}

}  // namespace kortavo::engine
