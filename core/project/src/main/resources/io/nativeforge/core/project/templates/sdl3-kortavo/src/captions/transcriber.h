// Where a speech recognizer plugs in. docs/CAPTIONS.md shows how to add one, such as whisper.cpp.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "base/progress.h"
#include "base/status.h"
#include "captions/cue.h"

namespace kortavo::captions {

// What recognizers want to hear: one channel, 16 000 samples a second, from -1 to 1.
struct Speech {
    static constexpr int kRate = 16'000;

    std::vector<float> samples;

    Micros duration() const { return static_cast<Micros>(samples.size()) * kSecond / kRate; }
};

struct Request {
    std::string language = "auto";  // what is spoken, as in captions/languages.h; "auto": find it out
    bool alsoEnglish = false;       // a translation besides
};

// What was said, in one language.
struct Transcript {
    std::string language;  // empty: not known
    std::vector<Cue> cues;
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

    // Whether it works with a model, a file the user has to bring: Preferences::speechModel.
    virtual bool needsModel() const { return false; }

    // Adds what was said to `found`, with word times when it knows them, and then a translation when it can and was asked
    // for one. Runs on a worker thread, so it may take minutes: it reports its progress and stops soon after a cancel.
    virtual Status transcribe(const Speech& speech, const Request& request, Progress& progress, std::vector<Transcript>& found) = 0;
};

using Transcribers = std::vector<std::shared_ptr<Transcriber>>;

}  // namespace kortavo::captions
