# How Kortavo is built

The program is meant to grow. So the question behind every decision here is: *when the next feature comes, how many files that
already work have to change?* For most features the answer is one, the table the feature is added to.

## Layers

Each folder of `src/` is a layer. It may only include the ones it points to, directly or further down.

```
base      results, time, worker jobs, files, text
timeline  what a project is: tracks, clips, looks, keyframes      -> base
edit      what can be done to a project; undo; snapping           -> timeline
captions  cues, languages, subtitle files, how a recognizer plugs in -> edit
speech    the recognizer: whisper.cpp                             -> captions
media     what is asked of codecs, as interfaces                  -> timeline
audio     mixing, stretching time, loudness and beats             -> media
render    what is seen at one moment; tables of effects           -> captions, media
storage   projects as JSON in folders                             -> timeline
engine    playing, previews, thumbnails, exporting, listening     -> audio, render
gl        the compositor, with OpenGL ES 3                        -> render
studio    a project while it is open; importing; captioning       -> engine, storage
ui        screens, panels and gestures, on a Canvas               -> studio
platform  SDL, Android and the desktop, behind interfaces         -> ui, gl
main.cpp  creates everything and connects it
```

* Only `platform/` and `main.cpp` know SDL and Android, and only `gl/` and `platform/` OpenGL. Everything else runs in the tests.
* `ui/` never sees the compositor and `gl/` never sees a button.
* `CMakeLists.txt` makes each layer a library, and `tests/layering_test.cpp` reads every `#include` and fails when one points the
  wrong way. The picture above cannot quietly stop being true.

## From a project to a picture

`timeline::Project` is a plain value: it can be copied, compared and saved, and holds no picture and no decoder. Everything else
follows from that.

1. `render::planFrame` turns a project and a time into a `FramePlan`: which layers, where, with which effects. No pixels yet, so the
   tests can read it.
2. `render::FramePainter` paints a plan. It asks a `media::FrameProvider` for the pictures.
3. The provider is the only difference between preview and export. `engine::PreviewFrames` never waits and gives the nearest picture
   it has. `engine::ExactFrames` waits for the right one. The export therefore looks like the preview, because it is the same code.

Pictures stay on the graphics chip all the way on a phone: the decoder writes into a hardware buffer, the compositor reads it as a
texture, and the encoder's input is what it paints on.

A shape stays a formula until the very end: `render::shapeAt` works out its outline as points, and one shader measures the distance to
them. So a shape is sharp at any size, and a new outline needs no new shader. An outline of the user (`timeline::Path`) can have
thousands of lines, so `gl::ShapeBands` sorts them into strips, and each strip only looks at its own. Texts that move by letters are drawn once into a texture,
and only the pieces of it move.

`engine::PreviewFrames` keeps a decoder when its clip is cut in two or another clip of the same file comes, and shows a rough picture
(`VideoReader::frameNear`) until the exact one is there. The pictures on the way from one to the other are only shown
while the movie plays: with a finger that has stopped, they would look like a movie that goes on by itself. While a finger runs over the timeline the picture is painted smaller.

Large videos get a light copy in the background (`engine::LightCopies`: 540 rows, every picture whole), and only the preview reads it.
`ExactFrames` has no way to it, so nothing of a copy can get into a movie. A decoder that fails is not the end of a video:
`VideoReader` says so with a null, and the preview opens the file again.

While playing, `ui::FramePace` measures how fast frames come and draws the preview with fewer rows on a phone that cannot keep up. The
export is not touched by it.

Sound goes through `audio::Mixer`, for the loudspeaker and for the file. While playing, the sound is the clock and pictures follow it.

## Which thread does what

| Thread | Work |
| --- | --- |
| the screen | events, the interface, painting the preview |
| one for each video on the screen | decoding for the preview, ahead of time |
| one that closes | ends decoders nobody needs, which takes a phone a moment |
| two for thumbnails, one for waveforms | `engine::AssetPreviews`, first rough and then exact; kept in `previews/` of the project |
| samples | the small pictures of effects and filters |
| one for light copies | `engine::LightCopies`, one video after the other; it waits while the movie plays |
| the loudspeaker's | `audio::Mixer`, through a buffer that `engine::Player` fills |
| one that saves | `studio::Saver` writes the project |
| workers | one job each that the user waits for, or not: exports, captions, imports, the reverser, the stabilizer |

Those that are not urgent step back (`base/threads.h`), so that the finger and the sound come first.

## Reverse and the stabilizer

Both look at a file once and keep what they found, so the preview stays quick.

* **Reverse.** Decoders only go forwards. `engine::reverse` writes the part a clip uses into a file in which every picture stands
  alone, and reads that one backwards into the file that stays. `Asset::reversedOf` remembers where it came from, and
  `edit::turnAround` changes the clip from one file to the other.
* **Stabilizer.** `engine::findMotion` compares each small gray picture of the video with the one before (Lucas and Kanade's method on
  copies of several sizes, with doubt about what moves in front) and adds the movements up to a `timeline::MotionPath`.
  `render::steadyAt` smooths it at the moment that is drawn and says how to move, turn and enlarge the picture so that it follows the
  smooth path and no edge gets into sight. One uniform of the layer shader does the rest.

## Effects

`Look::effects` is a list of `EffectUse`: an entry of the table, its strength, up to three dials, a color and a stretch of the clip.
The first one gets the picture of the layer and each other what the one before it made. `render::planFrame` leaves only those that work
at the moment, and the compositor goes from one texture to another. Dials belong to their entry, so panel, keyframes and file need
nothing for a new effect.

## Points

`studio::toPath` turns a shape or a text into a `timeline::Path`. A shape gives its corners; letters are painted large, and
`edit::traced` follows the border between light and dark. In both cases `edit::fitted` finds few curves through many points.
`edit/points.h` has the changes, one function each, and `ui/point_panel.cpp` the fingers.

## Editing

`edit/operations.h` has a function for each thing that can be done to a project. `edit::Editor` runs them on a copy and keeps the
old one: that is the whole undo. An operation that fails leaves nothing behind, and one that is added needs no undo code.

`studio::Session` offers this to the screens in three forms: `change()` for what ends at once, `tweak()` for a slider, and `drag()` for
a finger, which starts from the same project every time. The last two are one step to undo.

## Where to change what

| To add... | Write | In |
| --- | --- | --- |
| an effect, a transition, a filter | an entry with its GLSL and dials, or its numbers | `render/effects.cpp`, `transitions.cpp`, `filters.cpp` |
| something to do with points | a function, and a button | `edit/points.cpp`, `ui/point_panel.cpp` |
| an entrance or a movement | an entry with a function of time, for the clip, its words or its letters | `render/movements.cpp` |
| a way between two keyframes | an entry with its curve | `timeline/easing.cpp` |
| an outline of a shape | an entry with its corners | `render/outlines.cpp` |
| a ready shape or a ready text | an entry that sets the values | `render/shape_presets.cpp`, `render/text_presets.cpp` |
| a number that keyframes move | a field, and an entry | `timeline/clip.h` or `look.h`, `timeline/properties.cpp` |
| a backdrop | an entry with its formula | `render/artwork.cpp` |
| a font | an entry, and its files | `render/artwork.cpp`, `platform/font_book.cpp` |
| a tool | an entry of the table, and an operation | `ui/tool_bar.cpp`, `edit/operations.cpp` |
| a utility | an entry of the table | `ui/utility_panel.cpp` |
| a format of the movie | an entry | `ui/formats.h` |
| a setting | a field, and a row | `storage/preferences.h`, `ui/settings_view.cpp` |
| a panel | a `Panel` | `ui/panels.h` and the file it belongs to |
| a kind of clip | a struct in `Content` | `timeline/clip.h`; the compiler then lists every place that must know it |
| something every clip has | a field | `timeline/look.h`, `storage/project_json.cpp`, `render/frame_plan.cpp` |
| a language to choose | an entry | `captions/languages.cpp` |
| a speech recognizer | a `captions::Transcriber` | `transcribers()` in `main.cpp`; see [CAPTIONS.md](CAPTIONS.md) |
| a subtitle format | a reader and a writer | `captions/subtitle_file.cpp` |
| something to ask the phone | a method in `studio/phone.h` | both phones in `platform/`; what only Java can do goes into NativeForge's android-bridge first |
| a color, a corner radius, another palette | | `ui/theme.h` |

New files are picked up by CMake on their own. Effects show up in their panel, with a picture of what they do, without another line.

## Rules that keep it simple

* **Errors are values.** What can fail returns a `Status` with a sentence for the user.
* **The screen never waits.** Long work goes to a `studio::Worker`: it gets a `Progress`, touches only what it was given, and what
  follows runs back on the thread of the screen.
* **Each thread has its own.** A reader, a mixer or a painter belongs to the thread that made it. What crosses threads is a value or
  is shared and never changes.
* **A frame is drawn from the state, all of it.** While drawing, a screen notes what can be touched where (`ui::TouchMap`), so what is
  seen and what reacts cannot disagree. Nothing is drawn while nothing changes.
* **Nothing is half done.** Projects are written under another name and renamed when complete, and an export that fails is deleted.
* **A project is a folder** with everything it uses, so it survives when the gallery is tidied up.

## Tests

`tests/` needs no window, no phone and no codec. `ui_test.cpp` drives the whole program by what is written on its screen: it taps
the +, adds a video, exports it and looks at what the encoder got. `edit_test.cpp` also throws thousands of random edits at a
project and checks after each that it still makes sense. Add a test there for a feature, and one beside the layer for the logic.

## What comes next

1. Curves of speed: `MediaContent::speed` becomes an `Animated`, and `sourceTimeAt` its integral.
2. Several clips selected at once: `Session::selection()` becomes a set.
3. Filters from .cube files: another kind of entry in `render/catalog.h` with a 3D texture.
4. Templates: a project whose media are exchanged is one already, `edit::replaceMedia` does the work.
