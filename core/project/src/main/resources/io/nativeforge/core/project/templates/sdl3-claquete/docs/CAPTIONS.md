# Captions from speech

The way from the sound to captions on the screen exists and is in use. What is missing is the recognizer: something that turns
sound into words. It plugs in at one place.

```
project -> engine::listen -> captions::Transcriber -> captions::reflow -> caption track
           mixes the videos   speech to cues,          cuts long cues     one step to undo
           to 16 kHz, mono    THIS IS WHAT YOU ADD     into readable ones
```

`captions::SpeechFinder` goes this way today. It finds only when somebody speaks, and the user writes the text.

## The interface

`src/captions/transcriber.h`:

```cpp
virtual bool writesText() const = 0;
virtual Status transcribe(const Speech& speech, const std::string& language, Progress& progress, std::vector<Cue>& cues) = 0;
```

* `speech.samples` is one channel at 16 000 samples a second from -1 to 1, which is what Whisper, Vosk and most others expect. Music
  tracks are left out, because they only make it harder.
* It runs on a worker thread and may take minutes. Call `progress.report(0..1)`, and stop when `progress.cancelled()`.
* Fill `cues` with times from the start of `speech`. Any length will do: they are cut into captions of at most 32 letters
  (`captions::CueLimits`).
* If the recognizer knows when each word is said, put that into `Cue::words`, counted from the start of the cue. The words then light
  up exactly on time; without it, they share the time by their length.

## Adding whisper.cpp

[whisper.cpp](https://github.com/ggml-org/whisper.cpp) (MIT) runs OpenAI's Whisper on the processor of the phone, without a network. What
follows is a sketch that was **not compiled**: compare the names with the `whisper.h` you download.

1. Put its sources into `third_party/whisper.cpp`, and in `CMakeLists.txt`, below the layers:

   ```cmake
   set(WHISPER_BUILD_TESTS OFF)
   set(WHISPER_BUILD_EXAMPLES OFF)
   set(BUILD_SHARED_LIBS OFF)
   add_subdirectory(third_party/whisper.cpp EXCLUDE_FROM_ALL)
   claquete_layer(speech claquete_captions whisper)
   target_link_libraries(main PRIVATE claquete_speech)
   ```

2. Write the adapter, `src/speech/whisper_transcriber.cpp`. Nothing else knows Whisper:

   ```cpp
   Status WhisperTranscriber::transcribe(const Speech& speech, const std::string& language, Progress& progress, std::vector<Cue>& cues) {
       const std::unique_ptr<whisper_context, decltype(&whisper_free)> whisper(
           whisper_init_from_file_with_params(model_.c_str(), whisper_context_default_params()), whisper_free);
       if (!whisper) return Status::failure("The speech model cannot be read");

       whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
       params.language = language.c_str();  // "auto" finds it out
       params.token_timestamps = true;
       params.split_on_word = true;
       params.max_len = 1;                  // a segment for each word, so each has its time
       params.progress_callback_user_data = params.abort_callback_user_data = &progress;
       params.progress_callback = [](whisper_context*, whisper_state*, int percent, void* to) { static_cast<Progress*>(to)->report(percent / 100.0); };
       params.abort_callback = [](void* of) { return static_cast<Progress*>(of)->cancelled(); };

       const int result = whisper_full(whisper.get(), params, speech.samples.data(), static_cast<int>(speech.samples.size()));
       if (progress.cancelled()) return Status::cancelled();
       if (result != 0) return Status::failure("The speech could not be recognized");

       std::vector<timeline::TimedWord> words;
       for (int i = 0; i < whisper_full_n_segments(whisper.get()); i++) {
           constexpr Micros kTick = kSecond / 100;  // Whisper counts hundredths
           words.push_back({whisper_full_get_segment_text(whisper.get(), i), whisper_full_get_segment_t0(whisper.get(), i) * kTick,
                            whisper_full_get_segment_t1(whisper.get(), i) * kTick});
       }
       cues = layOut(words, CueLimits{});  // captions/cue_layout.h
       return Status::success();
   }
   ```

   Trim the space Whisper puts before each word, and leave out empty segments.

3. Add it to the list in `src/main.cpp`. Its button appears in the *Captions* panel on its own:

   ```cpp
   captions::Transcribers transcribers() {
       return {std::make_shared<speech::WhisperTranscriber>(modelPath()), std::make_shared<captions::SpeechFinder>()};
   }
   ```

4. Add `speech` to the map in `tests/layering_test.cpp`: it may include `speech`, `captions`, `timeline` and `base`.

5. The model is a file of its own, from about 75 MB for the smallest. Do not put it into the project's sources: let the user choose
   the file once with `Phone::pick` and copy it to the program's folder with `Phone::copy`.

### What to expect

* Build it with optimization, also while developing: a debug build of ggml is many times slower.
* The smallest models are the ones for a phone. Try them with your language before a larger one.
* Whisper sometimes hears words in silence. `SpeechFinder` knows where there is speech: keeping only words inside its cues removes most
  of them.

## Another recognizer

Vosk, sherpa-onnx or a server of your own are the same three steps: a class, a library, an entry in `transcribers()`. For a server, tell
the user before the sound leaves the phone.
