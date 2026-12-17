# Meson support and stability/QOL pass

## Why

The owner asked (2026-12-16) for Meson build support, plus a set of polish items before the
app is stabilised: clean menu labels (no keyboard shortcuts in them), a less sensitive
"swipe to open the explorer", colored build output, a read-only project mode, a Cython
example, more syntax highlighting, simple QOL, a security check and bug fixes. English only.

## Scope of this branch

The other items were split into their own pull requests (#117 labels and swipe, #118 syntax
highlighting, #119 read-only mode, #121 colored output, #122 Quanta), so this branch carries
only Meson, the bundled Meson and Cython packages and the Cython (Meson) example. Sections
below about those other items record the design discussion only.

## Meson

### Constraints found

* Termux's main repository has **no `meson` and no `cython` package**: Termux users install
  them with `pip`. `pip` downloads unpinned code, which breaks the rule that every archive
  has a SHA-256 from a trusted index (docs/SECURITY.md).
* Meson and Cython are pure Python and both run straight from their source trees
  (`meson.py`, `cython.py`). Only the interpreter (Termux's `python`) is native.

### Approaches

1. **Bundled pure-Python packages (chosen).** `packages/build-android-libs.sh` downloads the
   PyPI source tarballs (pinned in `packages/sources.sha256`), copies the runnable tree into
   `share/<tool>/` and packs an architecture-independent (`all`) isolated package, like the
   header-only libraries. The index entry depends on `python` (resolved from Termux) and
   declares the entry script in a new `build.tools` map (`{"meson": "share/meson/meson.py"}`).
   Size: about 0.65 MB (Meson 1.12.1) and 0.9 MB (Cython 3.3.2) of `tar.xz` per APK.
2. A remote PyPI wheel listed in the bundled index (`https` + SHA-256). Smaller APK, but the
   only bundled entry that downloads, and wheels are not built by our script.
3. Run `pip install meson` for the user. Unpinned; rejected.

### Design

* `BuildSystemKind.MESON("Meson", "meson.build")` with `toolPackages = ["meson"]`: packages a
  build system itself needs. `BuildProjectUseCase` installs them like project packages and
  passes them to the build request (so the build sees `meson`'s `tools`).
* `NativeDependency.tools: Map<String, File>` (from `BuildMetadata.tools`, relative to the
  install root). `Toolchain.python` = `<bin>/python3`.
* `MesonBuildSystem` (core/build):
  * build folder `<build>/<type>-meson` (never shared with CMake's folders);
  * writes `nativeforge-native.ini` (Meson native file): `c`, `cpp`, `pkg-config`, `cython`
    (when the cython package is installed) binaries, and `c_args`, `cpp_args`,
    `c_link_args`, `cpp_link_args` with the same flags and package libraries CMake gets;
  * `meson setup` runs only when the folder is not configured yet or when the setup
    arguments changed (a stamp file `nativeforge-setup.txt`); otherwise ninja regenerates by
    itself when `meson.build` changes. A failed setup removes the stamp so it runs again.
  * then `ninja -C <build> -j N [target]` (the build target, `buildTarget`) and arguments;
  * `ProjectConfig.mesonOptions` (`-D` options) and build type (`debug`/`release`);
  * the program comes from Meson's introspection (`meson-info/intro-targets.json`, tests from
    `intro-tests.json`) and the same resolver as CMake (`CMakeRunTarget`, now tool-neutral):
    `runTarget` picks the program, otherwise the only/non-test/newest one.
  * `testCommand`: `python3 meson.py test -C <build> --print-errorlogs`.
* Detection: `meson.build` → MESON, after CMake (projects shipping both keep CMake, which
  needs no Python) and before Make/Ninja.
* clangd: Meson writes `compile_commands.json` in its build folder; the existing lookup of the
  newest database in the build folders is used for Meson too.
* Trust dialog: "Meson runs meson.build and every file it includes (it can run any command)".
* App: Meson in the build-system pickers and hints, Build settings shows options and the run
  target, "Choose program to run…" and "Run tests" work for Meson.
* New projects: template sources get a `meson.build` (`TemplateSources.mesonBuild`).

## Cython example

A Meson project (`cython-mandelbrot`, C): `main.pyx` compiled with `--embed`, linked with
Python (`py.dependency(embed: true)`), printing an ASCII Mandelbrot and timing typed `cdef`
code against plain Python. Packages: `cython`. Console runtime. `PYTHONHOME` is set in the
toolchain environment, so an embedded interpreter finds the standard library of Termux's
Python. Export to APK is not supported for it (the APK would need Python's standard library):
the template description says so.

## Other items

* **Menu labels**: drop `(Ctrl+…)` from menu and toolbar labels; settings descriptions that
  explain the shortcuts keep them.
* **Explorer swipe**: when the setting is on, the drawer no longer opens from any horizontal
  drag. It opens only from a drag that starts at the left edge (24 dp), moves at least 72 dp
  to the right, and stays mostly horizontal (dx ≥ 2.5 × |dy|). Closing by swipe is unchanged.
  Logic in a small pure class with JVM tests.
* **Colored output**: tools run with `CLICOLOR_FORCE=1`, `-fdiagnostics-color=always` (clang),
  Ninja/CMake/Meson colors. `core/common` `AnsiText` parses SGR codes (16/256/true color,
  bold, reset) into spans and strips other escapes. Diagnostics, failure logs and the remote
  web IDE use stripped text; the build output panel shows the colors.
* **Read-only mode**: `nativeforge.json` `"readOnly": true`, toggled from the project card
  menu (and shown as a badge). The editor is not editable, the explorer hides create/rename/
  delete/move, format and replace are disabled, autosave does nothing; build and run work.
  Turned off from the same menu.
* **Syntax highlighting**: Lua, Meson (small grammar written here), Java, Kotlin, Rust, Zig,
  SQL, assembly, JavaScript, HTML, CSS, Protocol Buffers, HLSL, WGSL, LLVM IR, WebAssembly
  text; Cython files use the Python grammar. Grammars from `tm-grammars` 1.32.22, passed
  through `tools/textmate-joni-compat.py`.

## Verification

JVM tests for every core change; Meson and Cython are exercised end to end on the build host
(Linux, host clang, real Meson 1.12.1 and Cython 3.3.2 from the pinned sources). What runs
only on a phone (Termux Python relocated into the app, the swipe feel, colors on screen) is
listed in the PR as device checks.
