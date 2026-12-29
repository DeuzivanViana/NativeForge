#include "studio/silence.h"

#include "captions/speech_finder.h"
#include "edit/operations.h"
#include "engine/transcription.h"

namespace kortavo::studio {
namespace {

constexpr Micros kBreath = kSecond * 15 / 100, kShortestSilence = kSecond / 2;

// What lies between the phrases, with a little air around each.
std::vector<edit::Span> silencesBetween(const std::vector<captions::Cue>& phrases, Micros end) {
    std::vector<edit::Span> silences;
    Micros from = 0;
    const auto add = [&](Micros to) {
        if (to - from >= kShortestSilence) silences.push_back({from, to});
    };
    for (const captions::Cue& phrase : phrases) {
        add(phrase.start - kBreath);
        from = std::max(from, phrase.end + kBreath);
    }
    add(end);
    return silences;
}

}  // namespace

void cutSilences(Session& session, Worker& worker) {
    session.pause();
    auto heard = std::make_shared<std::vector<captions::Transcript>>();
    media::MediaLibrary& library = session.tools().library;
    worker.run(
        "Looking for silences",
        [heard, &library, project = session.project()](Progress& progress) {
            captions::Speech speech;
            if (const Status status = engine::listen(project, false, library, progress, speech); !status.ok()) return status;
            return captions::SpeechFinder{}.transcribe(speech, {}, progress, *heard);
        },
        [&session, heard](const Status& status) {
            if (!status.ok()) return session.say(status);
            const std::vector<captions::Cue>& phrases = heard->front().cues;
            const timeline::Project& project = session.project();
            const std::vector<timeline::Clip>& clips = project.main().clips;
            const std::vector<edit::Span> silences = silencesBetween(phrases, clips.empty() ? 0 : clips.back().end());
            if (phrases.empty() || silences.empty()) return session.say(phrases.empty() ? "Nobody seems to speak here" : "There are no silences to cut");
            const Micros before = project.duration();
            session.change([&](timeline::Project& changed) { edit::cutOut(changed, silences); });
            session.say(preciseClockText(before - session.project().duration()) + " of silence cut out");
        });
}

}  // namespace kortavo::studio
