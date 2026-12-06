# Screenshots

F-Droid shows the PNG or JPEG files in `metadata/android/<locale>/images/phoneScreenshots/`
in name order. Languages without their own folder use the `en-US` ones, which are also
shown in the README.

| File | Shows |
| --- | --- |
| `01_editor.jpg` | Editor with syntax colours, shortcut and symbol bars |
| `02_explorer.jpg` | Explorer with the files of a multi-file project |
| `03_projects.jpg` | Projects with language, build system and libraries |
| `04_new_project.jpg` | New project: name, location and console templates |
| `05_new_project_examples.jpg` | New project: example projects |
| `06_new_project_options.jpg` | New project: language, standard and build system |
| `07_project_libraries.jpg` | Project libraries |
| `08_packages.jpg` | Packages: Android and Termux libraries |
| `09_model_viewer.jpg` | Asset viewer: glTF 3D model preview |
| `10_export.jpg` | Export: app name, package id, version, icon and display |
| `11_export_signing.jpg` | Export: permissions, APK or App Bundle and signing key |
| `12_settings.jpg` | Settings: app and editor themes, editor options |

The README shows them in three rows of four, so keep the count a multiple of four. Use a
two-digit prefix so F-Droid's name order matches the README. Captures from the app's UI
should all have the same size (1220 x 2712) and the same status and navigation bars, so
the rows line up.

The README also shows two captures of the remote IDE in a computer's browser and two of
the voxel sandbox example, kept in `docs/screenshots/` because F-Droid expects phone
captures here. Those sections also hold two images each, side by side. Crop the browser's
address bar from those so no local IP address is published.

Before adding a capture, remove its metadata (EXIF: date, device and Android build) and
check that it shows no personal data. A lossless way for JPEG files:

```bash
exiftool -all= -tagsfromfile @ -icc_profile -overwrite_original capture.jpg
```

Useful additions: a graphical program running full screen on the phone (SDL3 or
Vulkan), clangd completion and live errors in the editor, and tablet captures of the
split editor in `tenInchScreenshots/`.
