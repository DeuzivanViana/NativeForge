// Where a speech recognizer plugs in. docs/CAPTIONS.md shows how to add one, such as whisper.cpp.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "base/progress.h"
#include "base/status.h"
#include "captions/cue.h"

namespace claquete::captions {

// What recognizers want to hear: one channel, 16 000 samples a second, from -1 to 1.
struct Speech {
    static constexpr int kRate = 16'000;

    std::vector<float> samples;

    Micros duration() const { return static_cast<Micros>(samples.size()) * kSecond / kRate; }
};

class Transcriber {
public:
    virtual ~Transcriber() = default;

    virtual std::string id() const = 0;
    // For the button, and a line below it that says what it does.
    virtual std::string name() const = 0;
    virtual std::string description() const = 0;
    // False for one that finds only when somebody speaks.
    virtual bool writesText() const = 0;

    // Fills `cues`, with word times when it knows them. Runs on a worker thread, so it may take minutes: it reports its
    // progress and stops soon after a cancel.
    virtual Status transcribe(const Speech& speech, const std::string& language, Progress& progress, std::vector<Cue>& cues) = 0;
};

using Transcribers = std::vector<std::shared_ptr<Transcriber>>;

}  // namespace claquete::captions
