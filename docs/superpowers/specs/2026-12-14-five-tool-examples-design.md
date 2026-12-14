# Five new tool examples: design

Owner's ask (2026-12-14): "add 5 more useful tool examples", studying the complete tool examples
that already exist (NetSpecter, TagShell, Inode, the Slint dashboard) and matching them. Original
programs, polished, aimed at expert users. Not a Bluetooth scanner (another thread makes one).

## What the existing tools have in common

- A name of their own and a strong, consistent look (green terminal, CRT amber, black + amber).
- Several source files with a header per module; one language per example.
- They run on the existing hosts (NativeActivity, SDL3, SDL2) without new IDE code; Android APIs
  through JNI or the NDK; work off the render thread; desktop fallbacks where cheap.
- `ProjectTemplates.all` entry with a long `details`, export permissions, and a JVM test in
  `core/project` that pins the file list, packages, permissions and key API calls.

## The five tools

| Id | Name | Library | Lang | What it is |
| --- | --- | --- | --- | --- |
| `imgui-strata` | Strata | Dear ImGui + SQLite (SDL3, GLES3) | C++ | SQLite workbench: open any `.db`, schema tree, paged grid with sort and filter, SQL console with history and timings, EXPLAIN QUERY PLAN, PRAGMAs, integrity check, CSV export. |
| `raylib-seismo` | Seismo | raylib + NDK sensors | C++ | Sensor lab: every sensor with its specs, live oscilloscope, FFT spectrum, statistics (mean, RMS, noise, measured rate), CSV recording, level and compass. Sensors on their own looper thread. |
| `ncurses-bitsmith` | Bitsmith | ncurses | C | Crypto and encoding bench in the terminal: MD5, SHA-1, SHA-256, SHA-512, CRC-32, HMAC, Base64/Base32/hex/URL, JWT decode and HS256 check, TOTP/HOTP, UUID v4/v7, timestamps, number bases, password generator with entropy. Self-test against RFC vectors. |
| `sdl3-spacemap` | Spacemap | SDL3 + SDL3_ttf | C | Disk usage analyzer: background scan, squarified treemap coloured by file kind, drill down, largest files, totals per extension, duplicate finder (size, then hash), delete with a held confirmation. |
| `lvgl-tracer` | Tracer | LVGL (SDL2) + JNI | C | Internet diagnostics: DNS queries over UDP to a chosen resolver (dig style), ICMP ping and traceroute with unprivileged datagram sockets, TCP connect timing, TLS certificate chain and HTTP headers through Java, whois. |

## Approaches considered

1. **Five large single-library showcases of the NetSpecter size (6k lines each).** Too much code
   to review in one PR and slow to compile on a phone.
2. **Five mid-size tools (1.5–3k lines each), split into modules, each on a different library.**
   Chosen: complete enough to be useful every day, each teaches a different library, and the pure
   logic (hashes, DNS packets, treemap layout, FFT, SQL helpers) is in its own file that also
   builds on a computer.
3. **Tools that need new host APIs (GPS skyplot, microphone spectrum, USB serial).** Rejected: new
   Kotlin in `feature/runner` and new permissions for the IDE, more risk for an examples PR.

## Constraints

- No new host code, no new packages, no IDE permission changes. Version is not bumped.
- Exported apps declare what they use: storage (Strata, Spacemap), Internet (Tracer).
- Irreversible actions (delete files, write to a database) need an explicit confirmation.
- Each example gets a JVM test like `AndroidApiTemplatesTest`.
- Pure modules are checked on the build machine with test vectors before committing; every file
  is compiled with the NDK clang against the bundled headers (`app/bundled-packages`).

## Left to the builder

Colours and exact layouts per tool, within: dark, dense, monospace numbers, one accent colour each.
