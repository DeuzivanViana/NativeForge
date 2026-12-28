# Inode

An expert file manager for the phone, in C++20 on SDL3: black, one amber accent, rounded shapes and no more words on
the screen than it needs.

## What it does

* Two panes: one at a time as tabs, or side by side in landscape (or always, with the button at the top). Copy, move and
  extract go from the pane in use to the other one.
* Back and forward per pane, bookmarks, and a side panel with every storage volume and its free space.
* Copy, move, rename, delete, new file or folder, for many files at once, with progress and Cancel. Names that exist can be
  kept, skipped or replaced.
* Rename many files at once: find and replace, or a pattern such as `Trip ###` that numbers them, with a preview before
  anything changes.
* A recycle bin per volume: deleting is instant, and what is deleted can come back.
* Search by name, by pattern (`*.jpg`) and by text inside the files.
* ZIP, APK, JAR, tar, tar.gz and gz open like folders and extract safely. New ZIP files, larger than 4 GB too.
* What an APK is (name, icon, version, SDK levels), and installing it.
* The installed apps: open them, save their APKs (`.apks` for those in several parts), look inside, uninstall them. Those that
  came with the phone show with the hidden files. Android 11 and newer list every app only when the exported app has the
  permission "Installed apps".
* Thumbnails of pictures, and the icons of apps and APKs, in the list.
* Viewers for pictures (pinch, double tap, swipe to the next), text and hexadecimal, and a text editor with undo and redo.
* Checksums (CRC-32, MD5, SHA-1, SHA-256), compared with the one in the clipboard; permissions, owners and folder sizes.
* "Open with" and "Share".

## Touch

| Where | What |
| --- | --- |
| Tap a row | Opens it, or selects it while something is selected |
| Tap its icon | Selects it |
| Hold a row | Everything that can be done with it |
| Swipe left or right | The other pane; from the first one to the right, the side panel |
| Tap the path | The folders above |

## Build

In NativeForge press Run. "Run tests (CTest)" runs the unit tests in the terminal. On a computer, with SDL3, SDL3_image and
SDL3_ttf installed:

    cmake -S . -B build && cmake --build build && ctest --test-dir build
    build/main

How the code is organised, and how to add to it: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
