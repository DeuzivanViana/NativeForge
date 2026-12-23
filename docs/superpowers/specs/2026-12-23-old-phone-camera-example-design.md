# Old phone camera example (Pixelcam): design

## Intent

The owner asked for an example that uses Android's camera API and degrades the picture until it
looks like one from an old phone: clearly bad, and bad in the same way. The owner left the
graphics library and the details to the builder.

## Goals

* Live viewfinder from the NDK's Camera2 API (`camera2ndk` + `AImageReader`), no Java helper.
* The filter reproduces the causes, not only the look: cheap lens, tiny Bayer sensor, 8-bit
  converter, crude image processor, small JPEG, 65k (or 4096) color screen.
* Four phones: 3GP video 2003 (144x176), CIF 2002 (288x352), VGA 2004 (480x640), 1.3 MP 2006.
* Photos are real JPEG files of the period's size. Review, share, delete, copy to the gallery.
* Digital zoom, light (torch), front camera, synthetic shutter sound.
* A test scene when there is no camera (emulator, computer) or no permission yet.

## Non-goals

Video recording, manual exposure, a pixel-exact copy of one phone model (no reference unit to
measure): the numbers are typical of each class of phone.

## Constraints

* API level 24 calls only. `libcamera2ndk` and `libmediandk` are system libraries.
* The IDE's manifest must declare `CAMERA`: programs run inside the IDE's app. The program asks
  for it when it starts; exported apps get it from `AppPermission.CAMERA`.
* Debug builds are -O0 on the phone: the filter runs on its own thread, at preview size, and
  skips frames instead of queueing them.

## Approaches

1. **SDL3 + filter on the CPU** (picked). SDL3 asks for permissions, plays sound and scales a
   low resolution screen. The filter is plain C, so the preview and the saved photo go through
   the same code, and real JPEG compression (stb) gives real JPEG artifacts.
2. raylib + fragment shaders: faster, but Bayer noise, JPEG blocks and saving the photo need
   several passes and a second implementation for the file; permissions need hand-written JNI.
3. SDL3's own camera API: less code, but hides the Android API the owner asked to show.

## Structure

`filter.c` (pure C, no SDL or Android), `camera.c` (Camera2 and the test scene), `photos.c`
(files, gallery, share), `main.c` (screen, input, worker thread, sound), `pixelcam.h`.
