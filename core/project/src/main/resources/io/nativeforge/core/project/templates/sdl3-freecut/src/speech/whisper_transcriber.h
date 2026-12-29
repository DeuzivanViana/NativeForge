#pragma once

#include <functional>

#include "captions/transcriber.h"

namespace freecut::speech {

// Writes captions with whisper.cpp, OpenAI's Whisper on the processor of the phone: nothing leaves it.
class WhisperTranscriber final : public captions::Transcriber {
public:
    // `model` says where the file with the model is, each time one is needed.
    explicit WhisperTranscriber(std::function<std::string()> model) : model_(std::move(model)) {}

    std::string id() const override { return "whisper"; }
    std::string name() const override { return "Write the captions"; }
    std::string description() const override { return "From what is said, word by word"; }
    bool writesText() const override { return true; }
    bool needsModel() const override { return true; }
    Status transcribe(const captions::Speech& speech, const captions::Request& request, Progress& progress, std::vector<captions::Transcript>& found) override;

private:
    std::function<std::string()> model_;
};

}  // namespace freecut::speech
