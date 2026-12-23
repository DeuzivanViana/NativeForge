# Old phone camera example (Pixelcam) Implementation Plan

**Goal:** Template `sdl3-pixelcam`: live camera and photos with the quality of a 2002-2006 phone.

**Spec:** `docs/superpowers/specs/2026-12-23-old-phone-camera-example-design.md`

## Global Constraints

* C only, runtime SDL3, packages `sdl3`, `stb`; linker flags `-lcamera2ndk -lmediandk -landroid -llog`.
* Export permission `AppPermission.CAMERA`. No version bump.

## Review Focus

* Row and pixel strides of YUV_420_888 differ per phone (planar, semi-planar, padded rows).
* Sensor orientation, front camera mirroring, tablets whose natural orientation is landscape.
* Pause/resume: the camera closes in the background and opens again; unplugged or taken cameras.
* Camera callbacks run on other threads; closing must not race with the filter thread.

### Task 1: Filter
- [x] Host tests first: output size, determinism per seed, orientation (0/90/180/270, mirror),
      strides, clipped highlights, more noise in the dark, JPEG blocks, LCD color count.
- [x] `pixelcam.h`, `filter.c`.

### Task 2: Camera, photos, screen
- [x] `camera.c`, `photos.c`, `main.c`; build with the NDK for the three ABIs without warnings.
- [x] Run on a computer with the test scene; check screenshots.

### Task 3: Template and IDE
- [x] `ToolTemplatesTest`, `NewProjectChoicesTest` first, then `ProjectTemplates`.
- [x] `CAMERA` in the IDE manifest, ROADMAP, README. Run `:core:project:test`.
