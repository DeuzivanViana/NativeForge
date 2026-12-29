#include "studio/captioning.h"

#include <cstdio>

#include "base/files.h"
#include "captions/caption_track.h"
#include "captions/languages.h"
#include "captions/speech_model.h"
#include "captions/subtitle_file.h"
#include "captions/translation.h"
#include "engine/transcription.h"

namespace freecut::studio {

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

void exportSubtitles(Session& session, const std::string& extension, const std::string& language) {
    const std::vector<captions::Cue> cues = captions::fromProject(session.project(), language);
    if (cues.empty()) return session.say("There are no captions yet");
    Tools& tools = session.tools();
    const std::string path = files::join(tools.store.exportFolder(), files::nameOf(session.project().name) + (language.empty() ? "" : "." + language) + extension);
    Status status = files::write(path, extension == ".vtt" ? captions::toWebVtt(cues) : captions::toSubRip(cues));
    if (status.ok()) status = tools.phone.saveAs(path);
    session.say(status);
}

void transcribe(Session& session, Worker& worker, std::shared_ptr<captions::Transcriber> transcriber, const captions::Request& request) {
    session.pause();
    auto found = std::make_shared<std::vector<captions::Transcript>>();
    media::MediaLibrary& library = session.tools().library;
    const bool writesText = transcriber->writesText();
    worker.run(
        transcriber->name(),
        [found, transcriber, request, &library, project = session.project()](Progress& progress) {
            return engine::transcribe(project, false, *transcriber, request, library, progress, *found);
        },
        [&session, found, writesText](const Status& status) {
            if (!status.ok()) {
                session.say(status);
                return;
            }
            session.change([&](timeline::Project& project) {
                // Captions of an unknown language would lie in the same place.
                captions::removeLanguage(project, "");
                for (const captions::Transcript& transcript : *found) captions::addToProject(project, transcript.cues, true, transcript.language);
            });
            if (!writesText) return session.say(std::to_string(found->front().cues.size()) + " phrases found. Tap each one to write it");
            std::string languages;
            for (const captions::Transcript& transcript : *found) languages += (languages.empty() ? "" : ", ") + std::string(captions::languageName(transcript.language));
            session.say(std::to_string(found->front().cues.size()) + " captions written: " + languages);
        });
}

bool hasModel(const Tools& tools) { return files::exists(tools.preferences.get().speechModel); }

void importModel(Session& session, Worker& worker, const PickedFile& file) {
    session.pause();
    Tools& tools = session.tools();
    const std::string path = tools.preferences.beside("speech-model.bin");
    worker.run(
        "Bringing the model in",
        [&phone = tools.phone, source = file.source, path](Progress& progress) {
            const std::string fresh = path + ".new";
            Status status = phone.copy(source, fresh, progress);
            if (status.ok() && !captions::looksLikeModel(fresh)) status = Status::failure("This is not a model for whisper.cpp. Its name begins with \"ggml-\"");
            if (status.ok() && std::rename(fresh.c_str(), path.c_str()) != 0) status = Status::failure("The model cannot be kept");
            if (!status.ok()) std::remove(fresh.c_str());
            return status;
        },
        [&session, path](const Status& status) {
            if (!status.ok()) return session.say(status);
            session.tools().preferences.change([&](storage::Preferences& to) { to.speechModel = path; });
            session.say("The model is ready");
        });
}

void copyForTranslation(Session& session, const std::string& from, const std::string& to) {
    const std::vector<captions::Cue> cues = captions::fromProject(session.project(), from);
    session.tools().phone.setClipboard(captions::toLines(cues, captions::languageName(to)));
    session.say("Copied. Paste it into a translator, copy the answer, and come back");
}

void pasteTranslation(Session& session, const std::string& from, const std::string& to) {
    const std::vector<captions::Cue> cues = captions::fromProject(session.project(), from);
    const std::vector<captions::Cue> translated = captions::fromLines(session.tools().phone.clipboard(), cues);
    if (translated.empty()) return session.say("The clipboard holds no translation of these captions");
    session.change([&](timeline::Project& project) { captions::addToProject(project, translated, true, to); });
    session.say(std::to_string(translated.size()) + " of " + std::to_string(cues.size()) + " captions in " + std::string(captions::languageName(to)));
}

}  // namespace freecut::studio
