# Home screen widget that runs a project: design

## Intent

The owner asked for a "shortcut" that runs an app made in NativeForge from an Android home
screen widget, fitting the existing project model (workspace projects and folders opened from
shared storage or an SD card). The widget looks like the project (its SVG icon and colour from
"Icon and color…") and can show a picked image instead, set in the project's widget settings.
It has to be organized and secure.

## Goals

* A 1x1 widget: the project's icon on its colour (or initials), or a custom round image, and the
  project's name.
* A tap does what the Run button does: brings libraries up to date, installs missing packages,
  builds only what changed, and starts the program in the terminal or the runner.
* Two ways to add it: "Home screen widget…" in a project's menu (preview, image choice, "Add to
  home screen" through `requestPinAppWidget`), or the launcher's widget list, which opens a
  project picker.
* Deleted, forgotten or unavailable projects (SD card removed) show "Not found"; a tap offers
  to choose another project.
* Untrusted projects, a missing toolchain or a failed build stop with a message and "Open in
  NativeForge".

## Non-goals

* No periodic updates (`updatePeriodMillis = 0`); the app redraws widgets when it goes to the
  background and when a widget is placed or bound.
* No build log in the widget card: the IDE shows it.
* Starting a program after the user left the card: Android blocks activity starts from the
  background, so the build finishes and the next tap runs at once.

## Approaches considered

1. **App widget + launch activity (chosen).** Real widget the owner asked for, works on every
   launcher, can show state (missing project).
2. Pinned shortcuts (`ShortcutManager.requestPinShortcut`): simpler, but they are not widgets,
   cannot show a "not found" state and depend more on the launcher.
3. Running the build inside the widget's receiver: a receiver has seconds, not minutes, and
   cannot show progress or errors.

## Design

* `core/project`
  * `model/WidgetSettings` in `nativeforge.json` (`widget.image`, project-relative path or null).
  * `widget/WidgetBindings`: widget id → project key, JSON in the app's private storage,
    atomic writes, tolerant reads, validated ids and keys.
  * `widget/ProjectWidgets`: binds and resolves through `ProjectRepository.open`, the IDE's own
    check (a workspace folder name that stays inside the workspace, or a folder the user opened).
  * `widget/ProjectWidgetLook`: label, icon, initials, colour (fixed per runtime when automatic,
    because the launcher is outside the IDE theme) and the custom image, which must stay inside
    the project, not be a link, exist, be an image file name and be at most 8 MiB.
* `app/.../widget`
  * `ProjectWidgetProvider` (exported, as widget providers must be) and `ProjectWidgetUpdater`:
    draw off the main thread, forget removed widgets.
  * `ProjectWidgetViews`: `RemoteViews` of `layout/widget_project.xml`; icons are vector
    drawables `ic_project_<id>.xml` made from the same Material icons the project list uses.
  * `ProjectWidgetLaunchActivity` (not exported): a tap's immutable PendingIntent carries only
    the widget id; one widget build at a time.
  * `ProjectWidgetConfigureActivity` (exported for launchers): accepts only widget ids of this
    app's provider and binds only a project the user taps.
  * `ProjectWidgetPinning` + `WidgetPinnedReceiver` (not exported): binds a pinned widget after
    checking its id and that the key opens.
  * `WidgetImages`: imports a picked picture as `widget-icon.png` (max 256 px, atomic) and draws
    it as a 192 px circle for the launcher.
* `MainActivity` opens a project for "Open in NativeForge" only when the intent carries a random
  per-process token, so other apps cannot drive the exported activity.

## Needs a phone to verify

Placing the widget from both paths, tapping it (console and graphical projects), the "Not
found" state after deleting a project or removing the SD card, and how it looks on a few
launchers.
