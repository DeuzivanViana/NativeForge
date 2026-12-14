# Five tool examples Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add five complete tool examples (Bitsmith, Strata, Spacemap, Seismo, Tracer) to the "New project" screen.

**Architecture:** Each tool is a folder of sources under `core/project/src/main/resources/io/nativeforge/core/project/templates/<id>/`, registered in `ProjectTemplates.all` (category EXAMPLE) and pinned by a JVM test. Pure logic sits in its own file with no UI or Android dependency, so it is unit-checked on the build machine with a throwaway harness.

**Tech Stack:** C17 / C++20, ncurses 6.6, Dear ImGui 1.93 + SQLite 3.55 on SDL3 + GLES3, SDL3 + SDL3_ttf, raylib 6.2 + NDK sensors, LVGL 9.6 on SDL2 + JNI. Kotlin + JUnit for the template tests.

**Spec:** `docs/superpowers/specs/2026-12-14-five-tool-examples-design.md`

## Global Constraints

- No new host code, packages or IDE permissions; no version bump.
- Template ids: `ncurses-bitsmith`, `imgui-strata`, `sdl3-spacemap`, `raylib-seismo`, `lvgl-tracer`.
- Every source compiles and links with NDK r27c clang `--target=aarch64-linux-android24`, `-Wall -Wextra`, `-shared -Wl,--no-undefined` (console: executable), against `app/bundled-packages/aarch64` headers and libraries.
- `@PROJECT_NAME@` is used for the window title / app name; no other placeholders.
- Destructive actions (delete files, write SQL) need an explicit confirmation.
- Code, comments and UI text in English.

## Review Focus

- Bitsmith: empty input and non-ASCII (UTF-8) input to every hash and encoder: correct output, no crash. Harness checks `""` vectors.
- Strata: a file that is not a database, or a read-only file: an error line, not a crash; writes only after the "Allow writes" switch. Template test pins `SQLITE_OPEN_READONLY`.
- Spacemap: symlink loops and unreadable folders during the scan: skipped (lstat, no following), counted as errors. Template test pins `lstat`.
- Seismo: a phone without a given sensor (barometer, gyroscope): listed as absent, no null dereference; FFT on fewer samples than the window.
- Tracer: a host that does not resolve, ICMP sockets refused by the kernel: a message, not a hang (all sockets have timeouts). Harness parses truncated DNS packets.

---

### Task 1: Bitsmith (ncurses, C)

**Files:**
- Create: `templates/ncurses-bitsmith/{bitsmith.h,crypto.c,codec.c,tools.c,ui.c,main.c}`
- Modify: `core/project/.../template/ProjectTemplates.kt` (entry after `sdl3-inode`-group examples)
- Test: `core/project/src/test/.../template/ToolTemplatesTest.kt` (new)

**Interfaces:** `crypto.c`: `md5`, `sha1`, `sha256`, `sha512`, `crc32`, `hmac(alg, key, msg, out)`; `codec.c`: base64/base32/hex/url encode+decode, `totp(secret, len, time, step, digits)`; `tools.c`: UUID v4/v7, entropy estimate, password generator, base conversion, self-test.

- [ ] Harness on the build machine: RFC 1321/3174/4231/4648/6238 and FIPS 180 vectors pass.
- [ ] NDK compile + link check passes.
- [ ] `ToolTemplatesTest.bitsmith...` pins files, `ncursesw`, CONSOLE runtime, self-test call.
- [ ] Commit.

### Task 2: Strata (ImGui + SQLite, C++)

**Files:** `templates/imgui-strata/{strata.h,db.cpp,browser.cpp,ui.cpp,platform.cpp,main.cpp}`; registry; test.

- [ ] Harness: `db.cpp` on host sqlite (open, list schema, page query, CSV quoting).
- [ ] NDK check; template test pins `sqlite3_open_v2`, `SQLITE_OPEN_READONLY`, storage permissions.
- [ ] Commit.

### Task 3: Spacemap (SDL3 + SDL3_ttf, C)

**Files:** `templates/sdl3-spacemap/{spacemap.h,scan.c,treemap.c,dupes.c,ui.c,platform.c,main.c}`; registry; test.

- [ ] Harness: squarified layout areas sum to the rectangle; scan of a temp tree with a symlink loop.
- [ ] NDK check; template test pins `lstat`, worker thread, held delete. Commit.

### Task 4: Seismo (raylib + NDK sensors, C++)

**Files:** `templates/raylib-seismo/{seismo.h,sensors.cpp,dsp.cpp,ui.cpp,views.cpp,main.cpp}`; registry; test.

- [ ] Harness: FFT of a 50 Hz sine at 400 Hz peaks at bin 50/400·N; stats of known data.
- [ ] NDK check; template test pins `ALooper_prepare` and `ASensorEventQueue_enableSensor` (registerSensor needs API 26, above the minimum 24). Commit.

### Task 5: Tracer (LVGL + JNI, C)

**Files:** `templates/lvgl-tracer/{tracer.h,dns.c,probe.c,java.c,ui.c,main.c}`; registry; test.

- [ ] Harness: DNS query encoding, response parsing incl. name compression and truncated packets.
- [ ] NDK check; template test pins `IPPROTO_ICMP`, `SSLSocket`/`getPeerCertificates`, INTERNET permission. Commit.

### Task 6: Docs and finish

- [ ] README example list, `docs/ROADMAP.md` Unreleased entry, `docs/ARCHITECTURE.md` if it lists examples.
- [ ] `./gradlew :core:project:test --configure-on-demand --no-configuration-cache` passes.
- [ ] Push, open PR, assign owner.
