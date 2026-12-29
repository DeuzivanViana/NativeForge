#pragma once

#include "studio/session.h"
#include "studio/worker.h"

namespace claquete::studio {

// Subtitle files in and out, and speech turned into captions.
void importSubtitles(Session& session, const PickedFile& file, bool replace);
// Writes a file whose name ends in ".srt" or ".vtt" and asks the user where to keep it.
void exportSubtitles(Session& session, const std::string& extension);
// Lets a recognizer make the captions, instead of those there are. Any Transcriber goes this way.
void transcribe(Session& session, Worker& worker, std::shared_ptr<captions::Transcriber> transcriber);

}  // namespace claquete::studio
