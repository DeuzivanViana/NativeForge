# Kortavo

A video editor for phones, in C++20 with SDL3, OpenGL ES 3 and Android's own codecs.

- **A timeline with layers**: videos and photos on the main track, and over them more videos, photos, texts, shapes,
  backdrops and effects, with as many sounds as you like.
- **Cutting**: split, trim, reorder by holding, duplicate, freeze, replace, reverse, slow motion and speed up to 8x with the pitch of
  voices kept. Edges snap to other clips, to the playhead, to your marks and to the beats of the music.
- **Stabilizer**: finds out how the camera trembled and holds the picture still, as strongly as you like.
- **Any format**: 9:16, 16:9, 1:1, 4:5 and more. A picture is seen whole, over its own blur or a color, or fills the screen.
- **A stack of effects**: 70 of them in ten groups with a search, up to eight on a clip, one over the other. Each has its strength,
  up to three settings that keyframes can move, a color, and the stretch of the clip it works on.
- **Looks**: 14 filters, 11 color adjustments, 30 transitions, crop, masks, green screen, opacity and blend modes.
- **Movement**: every number of a clip can go through keyframes, with a curve you bend between each two. 27 entrances and
  exits, for the clip, its words or its letters, and 12 movements that go on.
- **Vector shapes**: 19 outlines and your own drawing, with fill, gradient, line, dashes, glow, tilt, a line that draws
  itself, and copies in a row or a circle. All of it moves.
- **Points**: any text or shape turns into an outline to form by hand: move, add and take away points, bend curves with
  their handles, round single corners, cut holes with more contours, and let the form change from keyframe to keyframe.
- **Texts and captions**: 13 ready looks, fonts, outline, shadow, box, words that light up as they are said. SRT and WebVTT files go in and
  out.
- **Captions from speech**: whisper.cpp writes them on the phone itself, word by word, in the language it hears, and can
  add an English translation. Any other language goes through the clipboard: copy the lines, translate them where you like,
  paste them back. Each language has its own track and look.
- **Sound**: volume, leveling, fades, the sound taken off a video, voice-over, beats.
- **Export** up to 4K at 60 frames a second, in H.264 or H.265, to the gallery.
- **Utilities**: cut the silences out, save a picture, step frame by frame, scopes for light and colors, guides for thirds and
  for what the apps cover, and more.
- Dark, light or as the phone. The preview uses small copies of large videos and adapts to the speed of the phone; the export
  always reads the originals.
- Every change can be undone, and projects save themselves.

## Use it

1. Press **Run**, then **+** and **Add media**.
2. Tap a clip to work on it: the tools below change with what is selected. With nothing selected, they add things.
3. Drag the timeline to move through the movie, pinch it to zoom. Hold a clip to move it.
   The line in the middle is the playhead. A tap on its head leaves a red mark, for a beat or anything else; another tap takes it away.
   The arrows beside *Play* go to the start and end of the clip, then from cut to cut. Hold one to go to the end of the movie.
4. On the picture, drag what is selected, pinch it to size and turn it. With a keyframe set (the diamond beside *Play*), each
   change becomes another keyframe.
5. **Points**, for a text or a shape: tap a point on the picture and drag it, or swipe on the pad below for small steps. Two
   fingers enlarge the picture. A box drawn around points selects them all.
6. **Export**.

### Captions that write themselves

**Captions**, **Auto captions**. The first time it asks for a speech model: tap one and it is downloaded. *Base* is good in
English; *Small* is needed for Portuguese and most other languages and takes longer. After that no network is needed, and the sound never leaves the phone.

Voice-over needs the microphone, which the exported app may ask for. Inside NativeForge it only works when NativeForge itself
has that permission.

## Build

NativeForge builds it with CMake; **Run tests (CTest)** checks everything but the drawing and the codecs. On a computer with
SDL3, SDL3_image, SDL3_ttf, nlohmann-json and OpenGL ES, the programs `ffmpeg` and `ffprobe` do the work of the codecs:

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

## Where to go on

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) says how it is built and which file a new feature goes in.
[docs/CAPTIONS.md](docs/CAPTIONS.md) says how captions are made from speech, and how to plug in another recognizer.
