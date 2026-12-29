#include "studio/beats.h"

#include "audio/analysis.h"

namespace claquete::studio {

void markBeats(Session& session, Worker& worker) {
    const timeline::Clip* clip = session.selected();
    const auto* media = clip == nullptr ? nullptr : clip->as<timeline::MediaContent>();
    const timeline::Asset* asset = media == nullptr ? nullptr : session.project().asset(media->asset);
    if (asset == nullptr) return;
    const auto mark = [&session, id = clip->id](std::vector<Micros> beats) {
        session.change([&](timeline::Project& project) {
            if (timeline::Clip* marked = project.clip(id)) marked->sound.beats = beats;
        });
    };
    if (!clip->sound.beats.empty()) {
        mark({});
        return;
    }
    session.pause();
    auto beats = std::make_shared<std::vector<Micros>>();
    media::MediaLibrary& library = session.tools().library;
    worker.run(
        "Listening for beats",
        [beats, &library, path = asset->path](Progress& progress) {
            const std::unique_ptr<media::AudioReader> reader = library.openAudio(path);
            if (!reader) return Status::failure("The sound of this file cannot be read");
            *beats = audio::beatsOf(*reader, progress);
            return progress.cancelled() ? Status::cancelled() : Status::success();
        },
        [&session, beats, mark](const Status& status) {
            session.say(status);
            if (!status.ok()) return;
            mark(*beats);
            session.say(beats->empty() ? "No clear beat here" : std::to_string(beats->size()) + " beats marked. Clips stick to them");
        });
}

}  // namespace claquete::studio
