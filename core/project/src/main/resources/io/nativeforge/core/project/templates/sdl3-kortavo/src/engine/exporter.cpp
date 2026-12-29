#include "engine/exporter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "audio/mixer.h"
#include "engine/exact_frames.h"

namespace kortavo::engine {
namespace {

constexpr size_t kSoundBlock = 1024;
constexpr size_t kBackwardsBlock = media::kSampleRate / 2;  // each begins with a seek, so there are fewer
constexpr double kHevcSaves = 0.62;

int even(double value) { return static_cast<int>(std::lround(value / 2)) * 2; }

// Draws and mixes everything into the writer.
Status write(const timeline::Project& project, const media::MovieFormat& format, media::MovieWriter& writer, const ExportTools& tools, Progress& progress, Direction direction) {
    const bool backwards = direction == Direction::Backwards;
    const size_t longest = backwards ? kBackwardsBlock : kSoundBlock;
    const std::unique_ptr<render::FramePainter> painter = tools.graphics.makePainter();
    ExactFrames frames(tools.library, project);
    audio::Mixer mixer(tools.library);
    std::vector<float> sound(longest * 2);
    const Micros duration = project.duration();
    const int64_t count = std::max<int64_t>(1, duration * format.framesPerSecond / kSecond), samples = media::timeToSamples(duration);
    int64_t mixed = 0;
    for (int64_t i = 0; i < count; i++) {
        progress.waitWhileHeld();
        if (progress.cancelled()) return Status::cancelled();
        const Micros time = i * kSecond / format.framesPerSecond;
        const render::FramePlan plan = render::planFrame(project, backwards ? (count - 1 - i) * kSecond / format.framesPerSecond : time);
        frames.keepOnly(plan);
        painter->paint(plan, frames, format.width, format.height);
        painter->copyTo(writer.beginFrame(), format.width, format.height);
        if (Status status = writer.endFrame(time); !status.ok()) return status;

        // Sound keeps up with the pictures, so players find both close to each other in the file.
        const int64_t upTo = std::min(samples, media::timeToSamples(time + kSecond / format.framesPerSecond) + static_cast<int64_t>(longest));
        while (mixed < upTo) {
            const auto block = static_cast<size_t>(std::min<int64_t>(static_cast<int64_t>(longest), samples - mixed));
            mixer.mix(project, media::samplesToTime(backwards ? samples - mixed - static_cast<int64_t>(block) : mixed), sound.data(), block);
            if (backwards) audio::reverse(sound.data(), block);
            if (Status status = writer.addSound(sound.data(), block); !status.ok()) return status;
            mixed += static_cast<int64_t>(block);
        }
        progress.report(static_cast<double>(i + 1) / static_cast<double>(count));
    }
    return writer.finish();
}

}  // namespace

media::MovieFormat formatFor(const timeline::Project& project, const ExportSettings& settings) {
    media::MovieFormat format;
    const double aspect = project.canvas.aspect(), side = settings.shortSide;
    format.width = even(aspect >= 1 ? side * aspect : side);
    format.height = even(aspect >= 1 ? side : side / aspect);
    format.framesPerSecond = settings.framesPerSecond;
    format.codec = settings.codec;
    // Bits for each pixel and frame: 0.05 looks fine when little moves, 0.2 leaves nothing to wish for. More frames in
    // a second are more alike, so each needs less.
    const double pixels = static_cast<double>(format.width) * format.height, frames = 30 * std::pow(settings.framesPerSecond / 30.0, 0.7);
    const double bits = pixels * frames * (0.05 + 0.15 * std::clamp(settings.quality, 0.0f, 1.0f));
    format.videoBitRate = static_cast<int>(bits * (settings.codec == media::VideoCodec::Hevc ? kHevcSaves : 1));
    return format;
}

int64_t expectedSize(const media::MovieFormat& format, Micros duration) {
    return static_cast<int64_t>(toSeconds(duration) * (static_cast<double>(format.videoBitRate) + format.audioBitRate) / 8);
}

Status exportMovie(const timeline::Project& project, const media::MovieFormat& format, const std::string& path, const ExportTools& tools, Progress& progress, Direction direction) {
    if (project.duration() == 0) return Status::failure("There is nothing to export yet");
    Status status = Status::success();
    {
        const std::unique_ptr<media::MovieWriter> writer = tools.writers.create(path, format, status);
        if (writer) status = write(project, format, *writer, tools, progress, direction);
    }
    if (!status.ok()) std::remove(path.c_str());
    return status;
}

Pixels paintStill(const timeline::Project& project, Micros time, int height, media::MediaLibrary& library, Graphics& graphics) {
    const std::unique_ptr<OffscreenPainter> painter = graphics.makeOffscreen();
    if (!painter) return {};
    ExactFrames frames(library, project);
    return painter->paint(render::planFrame(project, time), frames, std::max(2, even(height * static_cast<double>(project.canvas.aspect()))), height);
}

}  // namespace kortavo::engine
