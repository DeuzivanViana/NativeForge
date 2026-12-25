# Licenses and privacy: design

## Problem

* The app carried neither the GPL's text nor the notices of its libraries, which their licenses ask for.
* TM4E and the JDT annotations (EPL-2.0, no GPL secondary license) cannot be combined with GPL code
  without the copyright holders' permission.
* Exported apps carried no notices of the libraries inside them, and nothing said that Slint and
  copyleft libraries set terms for the exported app.

## Decisions

* **One list.** `app/src/main/assets/legal/components.json` names every component, its license, link,
  text files and Maven coordinates. The Licenses screen, the exports, `THIRD_PARTY_NOTICES.md` and the web
  page come from it. `tools/licenses.py check` compares it with the bundled packages and Gradle's
  dependencies in CI, so a new dependency without a license fails.
* **Own list instead of a plugin.** AboutLibraries only sees Maven dependencies; most components here are
  native packages, themes, grammars and vendored files.
* **Additional permission** under GPLv3 section 7 in `LICENSE.exception`, for the two EPL-2.0 libraries only.
* **Exports** take notices from the installed packages (`share/licenses/<name>`, `share/doc/<name>`) of the
  project, plus the runtime's own components. The file is an asset, so the program can show it.
* **Advice, not refusal**, for Slint, GPL and LGPL libraries: which terms apply depends on what the author does.
* **No terms of use.** The GPL already covers warranty and liability, and forbids further restrictions.
* **Privacy text** ships in the app and on the page. NativeForge itself collects nothing.
