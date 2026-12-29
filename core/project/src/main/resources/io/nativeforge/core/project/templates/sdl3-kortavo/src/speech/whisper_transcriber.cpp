#include "speech/whisper_transcriber.h"

#include <whisper.h>

#include <algorithm>
#include <memory>
#include <thread>

#include "base/text.h"
#include "captions/languages.h"

namespace kortavo::speech {
namespace {

using captions::Transcript;
using timeline::TimedWord;

using Whisper = std::unique_ptr<whisper_context, decltype(&whisper_free)>;

// What a run reports, as a part of the whole.
struct Part {
    Progress& progress;
    double from, length;
};

// As many threads as there are fast cores on most phones. The slow ones would only hold the others up.
int threads() { return std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 4); }

// Whisper writes "[Music]", "(applause)" or notes where nobody speaks.
bool isNoSpeech(std::string_view text) {
    text = trimmed(text);
    return text.empty() || text.front() == '[' || text.front() == '(' || text.front() == '*' || text.starts_with("♪");
}

bool isWholeText(std::string_view text) { return validUtf8(text).size() == text.size(); }

// Tokens are pieces of words, and can be pieces of letters. A space before a token begins a new word; in languages without
// spaces every whole letter may.
void addWords(whisper_context* whisper, int segment, bool spaces, std::vector<TimedWord>& words) {
    constexpr Micros kTick = kSecond / 100;  // Whisper counts hundredths
    const whisper_token firstSpecial = whisper_token_eot(whisper);
    bool begins = true;
    for (int i = 0; i < whisper_full_n_tokens(whisper, segment); i++) {
        const whisper_token_data token = whisper_full_get_token_data(whisper, segment, i);
        if (token.id >= firstSpecial) continue;
        const std::string_view text = whisper_full_get_token_text(whisper, segment, i);
        if (text.empty()) continue;
        begins |= spaces ? text.front() == ' ' : isWholeText(words.empty() ? "" : words.back().text);
        const Micros start = token.t0 * kTick, end = std::max(token.t1 * kTick, start);
        if (begins) words.push_back({std::string(trimmed(text)), start, end});
        else {
            words.back().text += text;
            words.back().end = std::max(words.back().end, end);
        }
        begins = false;
    }
}

// Times are a guess of the model: they shall at least not go backwards.
void straighten(std::vector<TimedWord>& words) {
    Micros last = 0;
    for (TimedWord& word : words) {
        word.text = validUtf8(word.text);
        word.start = std::max(word.start, last);
        word.end = std::max(word.end, word.start);
        last = word.end;
    }
    std::erase_if(words, [](const TimedWord& word) { return word.text.empty(); });
}

Status run(whisper_context* whisper, const captions::Speech& speech, const std::string& language, bool toEnglish, Part part, Transcript& transcript) {
    whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    params.n_threads = threads();
    params.language = language.c_str();
    params.translate = toEnglish;
    params.token_timestamps = true;
    params.no_context = true;  // one mistake does not lead to the next
    params.suppress_nst = true;
    params.print_progress = params.print_realtime = params.print_timestamps = params.print_special = false;
    params.progress_callback = [](whisper_context*, whisper_state*, int percent, void* to) {
        const Part& now = *static_cast<Part*>(to);
        now.progress.report(now.from + now.length * percent / 100);
    };
    params.abort_callback = [](void* of) { return static_cast<Part*>(of)->progress.cancelled(); };
    params.progress_callback_user_data = params.abort_callback_user_data = &part;

    const int result = whisper_full(whisper, params, speech.samples.data(), static_cast<int>(speech.samples.size()));
    if (part.progress.cancelled()) return Status::cancelled();
    if (result != 0) return Status::failure("The speech could not be recognized");

    transcript.language = toEnglish ? "en" : whisper_lang_str(whisper_full_lang_id(whisper));
    for (int i = 0; i < whisper_full_n_segments(whisper); i++) {
        if (isNoSpeech(whisper_full_get_segment_text(whisper, i))) continue;
        std::vector<TimedWord> words;
        addWords(whisper, i, captions::writesSpaces(transcript.language), words);
        straighten(words);
        if (words.empty()) continue;
        captions::Cue cue{words.front().start, words.back().end, {}, {}};
        for (TimedWord& word : words) {
            cue.text += (cue.text.empty() ? "" : " ") + word.text;
            cue.words.push_back({std::move(word.text), word.start - cue.start, word.end - cue.start});
        }
        transcript.cues.push_back(std::move(cue));
    }
    return Status::success();
}

}  // namespace

Status WhisperTranscriber::transcribe(const captions::Speech& speech, const captions::Request& request, Progress& progress, std::vector<Transcript>& found) {
    whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);
    whisper_context_params params = whisper_context_default_params();
    params.use_gpu = false;
    const Whisper whisper(whisper_init_from_file_with_params(model_().c_str(), params), whisper_free);
    if (!whisper) return Status::failure("The speech model cannot be read. Choose another in the panel of the captions");
    if (progress.cancelled()) return Status::cancelled();

    const bool knowsAll = whisper_is_multilingual(whisper.get()) != 0;
    const bool twice = request.alsoEnglish && knowsAll && request.language != "en";
    const std::string language = knowsAll ? request.language : "en";
    if (language != "auto" && whisper_lang_id(language.c_str()) < 0) return Status::failure("The model does not know this language");
    Transcript spoken;
    if (Status status = run(whisper.get(), speech, language, false, {progress, 0, twice ? 0.5 : 1}, spoken); !status.ok()) return status;
    const std::string heard = spoken.language;
    found.push_back(std::move(spoken));
    if (!twice || heard == "en") return Status::success();
    Transcript english;
    if (Status status = run(whisper.get(), speech, heard, true, {progress, 0.5, 0.5}, english); !status.ok()) return status;
    found.push_back(std::move(english));
    return Status::success();
}

}  // namespace kortavo::speech
