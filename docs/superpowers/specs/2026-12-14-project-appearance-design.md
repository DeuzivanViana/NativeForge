# Project icon and colour, plain suggestions button: design

Requested by the owner on 2026-12-14 (thread "Personalizar ícones de projetos e editor"), with a
screenshot of the editor toolbar.

## Intent

1. The editor toolbar button that opens the suggestions list (added in PR #104) used a blue
   "sparkles" icon, which reads as an AI assistant (Gemini, Copilot). It should look like the
   other toolbar buttons: plain, grey, and a symbol people know from code editors.
2. Project cards on the home screen pick their icon and colour from the runtime (terminal,
   layers, gamepad). The owner wants to choose them, in a popup, when creating a project.

## Goals

* Suggestions button: a text glyph, `{…}` ("fill in code"), drawn in the toolbar's normal
  content colour like `//` and `⧉`, no accent tint.
* `nativeforge.json` gets `"appearance": { "icon": "auto", "color": "auto" }`. "auto" keeps
  today's choice (runtime icon, theme colour), so existing projects look the same.
* New project screen: an "Icon and colour" row in the Project section shows the badge and opens
  a dialog with a live preview, an icon grid and colour swatches, each with an Automatic choice.
* The same dialog is reachable from each project card's menu ("Icon and colour…"), saving
  through `ProjectRepository.saveConfig`.
* One icon choice shows the project's initials instead of a pictogram.

## Non-goals

Custom images as project icons (the export launcher icon already has `export.iconPath`), changing
the appearance from the workspace, the remote web IDE's project list.

## Approaches considered

* **Where to store it.** (a) `nativeforge.json`: travels with the project (zip, git), one place
  for project metadata, read by every screen that already has the config. (b) IDE private
  preferences keyed by path: per device, lost when a project is moved or cloned. Picked (a).
* **How to store it.** Enums would make an unknown value (a file written by a newer IDE) fail to
  parse the whole config. Ids are plain strings resolved by `ProjectIcon.fromId` /
  `ProjectColor.fromId`; unknown ids fall back to automatic.
* **Colours.** Theme roles only (accent, success…) would change with the theme and give few
  choices; fixed mid-tone hues (Tailwind 500 shades) read well on the dark and light themes.
  Automatic still uses the theme colours as today.

## Where things live

* `core/project/.../model/ProjectAppearance.kt`: `ProjectAppearance`, `ProjectIcon`,
  `ProjectColor` (ids, ARGB, automatic icon per runtime, initials). JVM tests next to it.
* `ProjectOptions.appearance`, applied by `SimpleTemplate.generate`.
* `app/.../ui/home/ProjectAppearanceUi.kt`: icon vectors, `ProjectBadge`, `ProjectAppearanceDialog`.
* `HomeViewModel.setAppearance` saves and refreshes the list.
