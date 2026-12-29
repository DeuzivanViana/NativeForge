#pragma once

#include "captions/transcriber.h"

namespace kortavo::captions {

// Finds when somebody speaks, by loudness over the background, and leaves the text to the user: captions that are in
// the right place already. It goes the whole way a recognizer will go.
class SpeechFinder final : public Transcriber {
public:
    std::string id() const override { return "speech-finder"; }
    std::string name() const override { return "Find the speech"; }
    std::string description() const override { return "An empty caption for each phrase"; }
    bool writesText() const override { return false; }
    Status transcribe(const Speech& speech, const Request& request, Progress& progress, std::vector<Transcript>& found) override;
};

}  // namespace kortavo::captions
