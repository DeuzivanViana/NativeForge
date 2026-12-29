#pragma once

#include "captions/speech_model.h"
#include "studio/session.h"
#include "studio/worker.h"

namespace kortavo::studio {

// Subtitle files in and out, and speech turned into captions.
void importSubtitles(Session& session, const PickedFile& file, bool replace);
// Writes a file whose name ends in ".srt" or ".vtt" and asks the user where to keep it.
void exportSubtitles(Session& session, const std::string& extension, const std::string& language);
// Lets a recognizer make the captions, instead of those there are in the languages it writes. Any Transcriber goes this way.
void transcribe(Session& session, Worker& worker, std::shared_ptr<captions::Transcriber> transcriber, const captions::Request& request);

// Brings the model of a recognizer into the program's own folder, and remembers it.
void importModel(Session& session, Worker& worker, const PickedFile& file);
// The same from the network. It is only kept when it is exactly the file that was meant.
void downloadModel(Session& session, Worker& worker, const captions::SpeechModel& model);
bool hasModel(const Tools& tools);
// What the captions are made of when the user has not said anything: the language of the phone.
std::string spokenLanguage(const Tools& tools);

// Another language made by any translator the user likes: the lines go there and come back through the clipboard.
void copyForTranslation(Session& session, const std::string& from, const std::string& to);
void pasteTranslation(Session& session, const std::string& from, const std::string& to);

}  // namespace kortavo::studio
