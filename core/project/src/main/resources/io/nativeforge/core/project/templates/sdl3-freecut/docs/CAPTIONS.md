# Captions from speech

```
project -> engine::listen -> captions::Transcriber -> captions::reflow -> a caption track for each language
           mixes the videos   speech to cues           cuts long cues     one step to undo
           to 16 kHz, mono                             into readable ones
```

Two recognizers go this way. `speech::WhisperTranscriber` writes what is said, and `captions::SpeechFinder` finds only when somebody
speaks, by loudness, and leaves the text to the user.

## Whisper

`src/speech/` is the only place that knows [whisper.cpp](https://github.com/ggml-org/whisper.cpp) (MIT), the library `whisper` of
NativeForge. It runs on the processor of the phone, without a network.

* **The model** is a file that is downloaded once. `captions/speech_model.cpp` lists the ones offered, with the SHA-256 each must have:
  larger ones understand more and take longer. `studio::downloadModel` brings one through `Phone::download` (`nf_download` of the
  android-bridge) and keeps it next to the preferences, and `studio::importModel` does so with a file the user has.
* **The language** is the one of the phone until the user chooses another, or lets Whisper find it out from the first seconds.
* **Words** are put together from Whisper's tokens, each with its time, so that they light up when they are said. Languages without
  spaces are cut by letters instead: `captions::limitsFor`.
* **English** is the one language Whisper translates into. It listens a second time for it.
* What it writes for noise, such as "[Music]", is left out.

Without the library, `CMakeLists.txt` leaves `src/speech/` out and the button is not there. Everything else works the same.

## Several languages

`timeline::Track::language` says whose captions a track holds. `captions::addToProject` makes one track for each and puts a new one
below or above the others, and a change of style goes to the captions of one language.

Any language can be made with any translator: `captions::toLines` writes numbered lines for the clipboard, and `captions::fromLines`
finds them again in the answer by their numbers, whatever was written around them.

## Another recognizer

A class, a library, an entry in `transcribers()` in `main.cpp`. `src/captions/transcriber.h` is the interface:

```cpp
virtual bool writesText() const = 0;
virtual bool needsModel() const { return false; }
virtual Status transcribe(const Speech& speech, const Request& request, Progress& progress, std::vector<Transcript>& found) = 0;
```

* `speech.samples` is one channel at 16 000 samples a second from -1 to 1. Music tracks are left out, because they only make it harder.
* It runs on a worker thread and may take minutes. Call `progress.report(0..1)`, and stop when `progress.cancelled()`.
* Add a `Transcript` to `found`: its language and its cues, with times from the start of `speech`. Any length will do: they are cut
  into captions that can be read (`captions::CueLimits`).
* If the recognizer knows when each word is said, put that into `Cue::words`, counted from the start of the cue. Without it, words
  share the time by their length.
* A new folder in `src/` is a layer: add it to `CMakeLists.txt` and to the map in `tests/layering_test.cpp`.
* For a server, tell the user before the sound leaves the phone.
