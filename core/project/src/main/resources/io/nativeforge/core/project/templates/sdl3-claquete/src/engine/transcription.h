#pragma once

#include "captions/cue_layout.h"
#include "captions/transcriber.h"
#include "media/media_library.h"
#include "timeline/project.h"

namespace claquete::engine {

// The sound of the project the way a recognizer wants it. Without the audio tracks when `musicToo` is false: songs
// only make it harder to understand what is said in the videos.
Status listen(const timeline::Project& project, bool musicToo, media::MediaLibrary& library, Progress& progress, captions::Speech& speech);

// The whole way from the project to captions, for a worker thread: listens, asks the recognizer, and cuts what it
// understood into captions that can be read. Every recognizer goes this way.
Status transcribe(const timeline::Project& project, bool musicToo, captions::Transcriber& transcriber, const std::string& language,
                  const captions::CueLimits& limits, media::MediaLibrary& library, Progress& progress, std::vector<captions::Cue>& cues);

}  // namespace claquete::engine
