# How Inode is built

The program is meant to grow for a long time. So the question behind every decision here is: *when the next feature comes, how
many files that already work have to change?* For most features the answer is one, the list the feature is added to.

## Layers

Each folder of `src/` is a layer. It may only include the ones it points to, directly or further down.

```
base      results, progress, worker jobs, text formats
codec     DEFLATE both ways, gzip, CRC and digests          -> base
files     listing, copying, searching, the recycle bin      -> codec
archive   ZIP, tar and gzip as trees; writing ZIP           -> files
browser   panes, places, history, settings                  -> archive
ui        screens, menus and dialogs, on a Canvas           -> browser
viewers   pictures, text, hexadecimal                       -> ui
actions   what can be done with files                       -> ui
platform  SDL, Android and the desktop, behind interfaces   -> ui
main.cpp  creates everything and connects it
```

* Only `platform/` and `main.cpp` know SDL and Android. Everything else runs in the unit tests, screens included.
* `actions/` and `viewers/` do not know each other, and nothing below knows them.
* `CMakeLists.txt` makes each layer a library, and `tests/layering_test.cpp` reads every `#include` and fails when one points the
  wrong way. The picture above cannot quietly stop being true.

## The four seams

New things enter the program at one of these. Each is a small interface or a plain struct.

**`browser::Place`** is anything a pane can show: a folder, the inside of an archive, search results, the recycle bin. Panes, actions
and viewers ask a place for its rows and never ask what it is made of.

**`ui::Action`** is something to do with files: a label, an icon, when it is offered and what it runs. Menus and bars show the list
they are given.

**`ui::FileHandler`** is a way to look at a file, with the kinds it is the default for.

**`browser::Storage`, `OtherApps`, `Packages`** are what only the phone can answer. `platform/android_phone.cpp` asks Android through
NativeForge's `android-bridge` library, `platform/desktop_phone.cpp` stands in on a computer, and the tests have their own.

## Where to change what

| To add... | Write | And list it in |
| --- | --- | --- |
| an action | a function in `actions/` that returns a `ui::Action` | `actions/actions.h`, `actions/catalog.cpp` |
| a viewer or an editor | a `viewers::Viewer` | `viewers/viewers.h`, `viewers/viewers.cpp` |
| an archive format | a subclass of `archive::Archive` | the table in `archive/formats.cpp` |
| a checksum | a subclass of `codec::Digest` | `standardDigests()` |
| something to browse (a server, the installed apps) | a subclass of `browser::Place` | whatever opens it |
| something to ask the phone | a method in `browser/phone.h` | both files in `platform/` |
| a sort order | a `SortKey` | `browser/row_order.cpp`, `actions/view_options.cpp` |
| an icon | an `ui::Icon` | `platform/icon_art.cpp` |
| a color or a corner radius | | `ui/theme.h` |

New files are picked up by CMake on their own.

## Rules that keep it simple

* **Errors are values.** What can fail returns a `Status` with a sentence for the user. Nothing below `platform/` throws.
* **The screen never waits.** Anything that can take long goes through `Workbench::run()`: the work gets a `Progress`, runs on a
  worker thread and touches nothing else; what follows runs back on the main thread. One job at a time.
* **Places never change** after they are made, so a worker can keep using one while the pane has moved on.
* **A frame is drawn from the state, all of it.** While drawing, a screen notes what can be touched where (`ui::TouchMap`), so what is
  seen and what reacts cannot disagree.
* **Nothing is half done.** Copies, ZIP files and settings are written under another name and renamed when complete.
* **Archives are not trusted.** Paths that lead out of the destination and symbolic links are never extracted.

## Tests

`tests/` needs no window and no phone. `ui_test.cpp` drives the whole program by what is written on its screen: it taps "Compress",
types a name, opens the ZIP it made and reads the file inside. Add a test there for a feature, and one beside the layer for the logic.

## What comes next

The seams above were chosen with these in mind. In a sensible order:

1. Rename many files with a pattern; compare a checksum with the clipboard: actions.
2. A text editor with undo: a viewer that saves through `files/`.
3. APK icons and picture thumbnails in the list: a cache behind `ui::PictureLoader`, filled by a worker.
4. The installed apps, and saving their APKs: a `Place` and two methods in `browser::Packages`.
5. More formats (7z, RAR, xz, zstd) and passwords: readers in `archive/`.
6. Changing files inside a ZIP: `archive/zip_writer` learns to copy entries as they are.
7. Servers (FTP, SFTP, WebDAV): a `Place`, with a stream where `realPath()` is empty.
8. APK tools such as signing and reading the binary manifest: a new layer beside `archive/`.
