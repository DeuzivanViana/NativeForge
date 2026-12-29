#include "studio/captioning.h"

#include <cstdio>

#include "base/files.h"
#include "captions/caption_track.h"
#include "captions/subtitle_file.h"
#include "engine/transcription.h"

namespace claquete::studio {

void importSubtitles(Session& session, const PickedFile& file, bool replace) {
    Tools& tools = session.tools();
    const std::string path = files::freePath(tools.store.exportFolder(), "subtitles");
    Progress progress;
    const Status copied = tools.phone.copy(file.source, path, progress);
    const std::optional<std::string> text = copied.ok() ? files::read(path) : std::nullopt;
    std::remove(path.c_str());
    const std::vector<captions::Cue> cues = text ? captions::parse(*text) : std::vector<captions::Cue>{};
    if (cues.empty()) {
        session.say("There are no subtitles in this file. It must be .srt or .vtt");
        return;
    }
    session.change([&](timeline::Project& project) { captions::addToProject(project, cues, replace); });
    session.say(std::to_string(cues.size()) + " captions added");
}

void exportSubtitles(Session& session, const std::string& extension) {
    const std::vector<captions::Cue> cues = captions::fromProject(session.project());
    Tools& tools = session.tools();
    const std::string path = files::join(tools.store.exportFolder(), files::nameOf(session.project().name) + extension);
    Status status = files::write(path, extension == ".vtt" ? captions::toWebVtt(cues) : captions::toSubRip(cues));
    if (status.ok()) status = tools.phone.saveAs(path);
    session.say(status);
}

void transcribe(Session& session, Worker& worker, std::shared_ptr<captions::Transcriber> transcriber) {
    session.pause();
    auto cues = std::make_shared<std::vector<captions::Cue>>();
    media::MediaLibrary& library = session.tools().library;
    const bool writesText = transcriber->writesText();
    worker.run(
        transcriber->name(),
        [cues, transcriber, &library, project = session.project()](Progress& progress) {
            return engine::transcribe(project, false, *transcriber, "auto", captions::CueLimits{}, library, progress, *cues);
        },
        [&session, cues, writesText](const Status& status) {
            if (!status.ok()) {
                session.say(status);
                return;
            }
            if (cues->empty()) {
                session.say("Nobody seems to speak here");
                return;
            }
            session.change([&](timeline::Project& project) { captions::addToProject(project, *cues, true); });
            session.say(std::to_string(cues->size()) + (writesText ? " captions written" : " phrases found. Tap each one to write it"));
        });
}

}  // namespace claquete::studio
