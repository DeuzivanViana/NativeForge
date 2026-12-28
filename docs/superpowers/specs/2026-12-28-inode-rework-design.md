# Inode rework: design

**Request.** Rework the `sdl3-inode` example: same visual identity (black, one amber accent, monospaced), more modern, rounded.
Features in the spirit of MT Manager and [MP-Manager](https://github.com/AbdurazaaqMohammed/MP-Manager), but not all of them now:
the code has to be organised so that it can keep growing. Extend `android-bridge` where Android is needed. Compatibility matters.

**Decisions.**

* The example was thirteen files around one `App` class of about sixty methods. Adding a feature meant changing it. It is now nine
  layers, following the chess example, with four seams for growth: `Place`, `Action`, `FileHandler` and the phone's services. The
  project's own `docs/ARCHITECTURE.md` describes them.
* No code, art or text was taken from MP-Manager (GPL-3.0 as well); it was used as a list of what such a tool does.
* Everything Android goes through `android-bridge` instead of JNI in the example. Two modules were missing: storage and packages.
  They are additions (1.1.0): existing names and signatures did not change, and an older host answers `NF_UNAVAILABLE`.
* DEFLATE stays inside the example, now in both directions, so it needs no library beyond SDL.
* CMake is the default build, for the tests; the built-in build works too.

**In this stage.** Panes with history, tabs, bookmarks, side panel, volumes, search, recycle bin, ZIP creation, checksums, APK
information and installation, viewers for pictures, text and hexadecimal, and everything the example did before.

**Left for later**, in the order the project's document gives: batch rename, text editor, thumbnails, installed apps, more archive
formats, editing inside a ZIP, network places, APK signing and manifest tools.

**Checks.** Unit tests on the host (the whole program behind a fake canvas), ZIP files compared with Python's `zipfile`,
screenshots on SDL's software renderer, NDK builds for arm64 and 32-bit arm, and Robolectric tests for the Kotlin side.
