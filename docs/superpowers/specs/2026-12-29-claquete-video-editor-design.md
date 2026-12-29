# Claquete, a video editor example (`sdl3-claquete`)

## Goal

A CapCut-like video editor as an example project: cuts, layers, overlays, captions and what a professional tool needs around them,
fast on a phone, and organised (SOLID, Clean Code) so that it can keep growing. The ground is prepared for a generator of captions from
the sound, which is not part of this work. Name, look and icons are original.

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

## Left out on purpose

Speech recognition, speed curves, selecting several clips, .cube filters, online templates and music.

## Checks

* Unit tests of all layers but `gl` and `platform`, with address, undefined-behaviour and thread sanitizers on a computer.
* Contact sheets of every effect, transition, filter, shape and mask, and screenshots of every panel, on a software renderer.
* NDK builds for arm64-v8a, armeabi-v7a and x86_64.
* `ClaqueteTemplateTest`: the file list equals the resource folder, layers, packages, permissions.

Voice-over inside the IDE needs `RECORD_AUDIO` in NativeForge's own manifest, which it does not declare; exported apps do.
