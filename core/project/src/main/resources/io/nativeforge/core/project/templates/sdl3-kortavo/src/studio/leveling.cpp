#include "studio/leveling.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "audio/analysis.h"

namespace kortavo::studio {
namespace {

constexpr float kWanted = 0.126f;  // 18 dB under the loudest there is, about where speech is in online videos
constexpr float kLoudest = 0.98f, kLeastVolume = 0.05f, kMostVolume = 2;

}  // namespace

void levelVolume(Session& session, Worker& worker) {
    const timeline::Clip* clip = session.selected();
    const auto* media = clip == nullptr ? nullptr : clip->as<timeline::MediaContent>();
    const timeline::Asset* asset = media == nullptr ? nullptr : session.project().asset(media->asset);
    if (asset == nullptr) return;
    session.pause();
    auto loudness = std::make_shared<audio::Loudness>();
    media::MediaLibrary& library = session.tools().library;
    const Micros from = media->sourceStart, to = from + timeline::sourceLength(*media, clip->duration);
    worker.run(
        "Measuring the volume",
        [loudness, &library, path = asset->path, from, to](Progress& progress) {
            const std::unique_ptr<media::AudioReader> reader = library.openAudio(path);
            if (!reader) return Status::failure("The sound of this file cannot be read");
            *loudness = audio::loudnessOf(*reader, from, to, progress);
            return progress.cancelled() ? Status::cancelled() : Status::success();
        },
        [&session, loudness, id = clip->id](const Status& status) {
            if (!status.ok()) return session.say(status);
            if (loudness->level <= 0) return session.say("There is nothing to hear in this clip");
            const float volume = std::clamp(std::min(kWanted / loudness->level, kLoudest / loudness->peak), kLeastVolume, kMostVolume);
            session.change([&](timeline::Project& project) {
                if (timeline::Clip* leveled = project.clip(id)) leveled->sound.volume = volume;
            });
            session.say("Volume set to " + std::to_string(std::lround(volume * 100)) + "%");
        });
}

}  // namespace kortavo::studio
