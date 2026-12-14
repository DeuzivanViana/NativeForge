# Editor suggestions, references and parameter hints: design

Requested by the owner on 2026-12-14 (thread "Melhorar sugestões e dicas do editor"), with a
screenshot of the completion list on a dark theme where the highlighted row was white with
white text.

## Intent

Make code intelligence usable on a phone: suggestions that can always be read, that open when
the user types a member access, that can be opened by hand when they don't, and two clangd
features the IDE did not expose yet (find references, parameter hints). Each new behaviour can be
switched off in Settings, so the owner can test with and without it.

## Goals

1. **Readable popups on every editor theme.** Sora's default colour for the highlighted
   completion row is `#eeeeee` whatever the theme, and 9 of the 30 bundled dark themes do not set
   `editorSuggestWidget.selectedBackground`; with "Enter accepts suggestion" the first row is
   always highlighted, so on those dark themes the first suggestion is white on white. The fix
   checks every popup colour (completion list, its highlighted row, secondary and matched text,
   diagnostic tooltip, text actions) against WCAG contrast and derives a readable one from the
   theme's own background and foreground when it fails.
2. **Member completion.** `.`, `->` and `::` already opened suggestions, but only when exactly
   one character was inserted: the symbol bar's `->` and `::` keys and keyboards that commit a
   word together with the dot never triggered it. The trigger now looks at the text after the
   insertion. A setting turns it off.
3. **Suggestions button.** The toolbar already had one, at the far end of a row that scrolls,
   so it was off screen on a phone. It moves next to undo/redo and gets its own setting.
4. **Find references** (Shift+F12, toolbar, command palette): clangd's `textDocument/references`
   shown as a list grouped by file, like Search in project; tapping a row opens the file there.
   Setting: on by default.
5. **Parameter hints** (Ctrl+Shift+Space, and automatically after `(` and `,`): clangd's
   `textDocument/signatureHelp` shown as a strip above the editor toolbar with the current
   parameter in bold and the overload count; it follows the caret and closes when the caret
   leaves the call. Setting: on by default.

## Non-goals

Code actions / quick fixes, inlay hints, a references panel docked in the workspace, the remote
web IDE (it has its own editor).

## Approaches considered

* **Popup colours.** (a) Add the missing keys to each theme JSON: fixes today's themes but not
  the next one, and a theme can still set unreadable pairs. (b) Subclass `TextMateColorScheme`
  and repair colours after every `applyDefault()` (theme changes call it again): covers every
  theme, present and future. Picked (b), with the colour rules as pure JVM code in
  `core/common` so they are unit tested.
* **Parameter hints UI.** (a) Sora's `EditorSignatureHelpWindow` (from its LSP module, which
  the app does not use). (b) A Compose strip in the workspace above the toolbar. Picked (b):
  no new dependency, same look as the rest of the app, and it never covers the caret line.
* **References UI.** Reuse the Search in project result rows (`SearchResult`), built from the
  LSP locations by a pure function in `core/codeintel`.

## Settings (Code intelligence section)

| Setting | Default | Effect |
| --- | --- | --- |
| Suggest after `.` `->` `::` | on | member completion trigger |
| Suggestions button | on | toolbar button that opens the list |
| Parameter hints | on | automatic hints after `(` and `,`, and the toolbar button (Ctrl+Shift+Space always works) |
| Find references | on | toolbar button (Shift+F12 and the command palette always work) |

## Left to the builder

Exact icons and strings; debounce delays (about 120 ms for hint updates).
