# Kortavo, a video editor example (`sdl3-kortavo`)

## Goal

A CapCut-like video editor as an example project: cuts, layers, overlays, captions and what a professional tool needs around them,
fast on a phone, and organised (SOLID, Clean Code) so that it can keep growing. The ground is prepared for a generator of captions from
the sound, which came in the second stage. Name, look and icons are original.

## Decisions

* **C++20, SDL3, OpenGL ES 3, NDK MediaCodec.** Android's codecs are free, hardware-made and need no large library such as FFmpeg,
  whose size and licences would weigh on the IDE. On a desktop the programs `ffmpeg` and `ffprobe` stand in, for development.
* **The project is a value.** Undo keeps old values, workers get copies, saving is a conversion. No command objects.
* **One compositor.** Preview and export paint the same `FramePlan`; only the provider of pictures differs (nearest versus exact).
* **Pictures stay on the graphics chip**: `AImageReader` buffers become external textures, and the encoder's input surface is drawn to.
* **Catalogs are tables** of GLSL, numbers and small functions. A new effect is one entry.
* **Immediate-mode screens** on a `Canvas`: what is drawn and what can be touched come from the same code, and tests drive the
  program by the texts on its screen.
* **`captions::Transcriber`** is the one place for a recognizer. `SpeechFinder` (loudness only) uses the whole path today, so that path is
  tested before a recognizer exists. `docs/CAPTIONS.md` in the project has the steps for whisper.cpp.
* **CMake only**: each layer is a library.

## Second stage (same day)

Asked for by the owner: the name Kortavo, neutral colors with a dark and a light look, settings, utilities, the format of the movie,
keyframes, vector shapes that move, animated texts, more effects, speed.

* **One table of numbers** (`timeline/properties.cpp`). Sliders, diamonds, curves, cutting and speed changes go through it, so
  everything can be animated without code for each number.
* **Shapes are polylines measured by one shader**, not pictures: sharp at any size, with line, trim, dashes, glow and copies for all.
* **Movements have a unit**: the clip, its words or its letters. The same small function moves any of them.
* **The palette is black, white and warm greys**, so that the only strong colors on the screen are those of the movie.
* **The preview adapts** its number of rows to the speed of the phone; the export never does.
* **Captions are written on the phone** by whisper.cpp, a bundled static library (`whisper`). The model is too large to bundle, and
  downloads stay the user's choice: the browser gets it, and the program imports the file.
* **One caption track for each language**, with its own style. Whisper translates into English only; other languages go through
  the clipboard as numbered lines, to whatever translator the user trusts. No network permission is needed.
* Files of the first version still open.

## Left out on purpose

Speed curves, selecting several clips, .cube filters, online templates and music.

## Checks

* Unit tests of all layers but `gl` and `platform`, with address, undefined-behaviour and thread sanitizers on a computer.
* Contact sheets of every effect, transition, filter, shape and mask, and screenshots of every panel, on a software renderer.
* NDK builds for arm64-v8a, armeabi-v7a and x86_64.
* `KortavoTemplateTest`: the file list equals the resource folder, layers, packages, permissions.

Voice-over inside the IDE needs `RECORD_AUDIO` in NativeForge's own manifest, which it does not declare; exported apps do.

## Stage 3: speed, reverse, stabilizer, compact look

Asked for: a timeline that loads faster, no black preview after a split, quick ways to the edges of a clip, delete without
scrolling, marks at the playhead, the bars of the phone, a soft color, a compact interface with a better home screen, reverse, a
stabilizer, and automatic captions in Brazilian Portuguese.

* **Preview.** The black picture came from a second decoder being opened for the new half while the first was still busy. Decoders
  belong to files now, not to clips. The stutters came from joining decoder threads and writing JSON on the screen's thread.
* **Thumbnails** are kept in `previews/`, which can be deleted at any time.
* **Reverse** makes a file instead of decoding backwards while playing: a phone would have to decode a second of video for each
  picture. It costs time and room once, and only for the part that is used.
* **Stabilizer.** The path is stored, the correction is worked out for each frame. So the strength can be changed without
  another look at the video. The correction is limited by the zoom, never the other way around: edges cannot show.
* **Marks** belong to the project and stay at their time when clips move, because they are mostly put to the music.
* **Captions.** The models stay out of the program (31 MB to 547 MB). The addresses are fixed to one revision, and what comes must
  have the expected SHA-256.
* **Bars of the phone.** `nf_system_bars` in the android-bridge, because SDL only knows "full screen" or not.

## Stage 4: a new name, stacked effects, points, light preview

Asked for: another name without legal trouble (UseCut if free), a preview lighter than the export, editing the points of texts and
shapes, a stack of effects with settings and stretches, a round + larger than the bar, a home screen without one large card, and an
end to previews that stand still while the sound goes on. Alight Motion was the example for the ideas; no code, art or text of it was used.

* **Name.** UseCut sounds like YouCut, a video editor with a very large audience. Kortavo gave no results in a web search and was chosen by
  the owner. Trademark registers were not searched.
* **Still preview.** An error of the decoder looked like the end of the video, and its last picture stayed for good. Null now means
  "failed", and the preview opens the file again. A slow decoder also went back to the last whole picture again and again.
* **Light copies** are made with the encoder of the phone, in the background and never while playing. The settings choose between
  automatic, original and fast. Only `PreviewFrames` knows them.
* **Effects** kept their old look with the settings they start with. Older projects open with their one effect as the first of the stack.
* **Points.** Letters are traced from a large picture instead of being read from the font file: that works for every font, also with
  letters that overlap, and needs no other library. All points share their keyframes, because a form changes as a whole.
* **Zoom while editing points** belongs to the preview, not to the clip.
