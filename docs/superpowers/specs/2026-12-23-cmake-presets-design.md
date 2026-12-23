# CMake presets

## Why

The owner's C++ template (`DeuzivanViana/Cpp-Template`) describes its builds in
`CMakePresets.json` (`debug`, `release`, `test`, `asan`) and points `.clangd` at `build/debug`.
NativeForge ignores that file: it configures the CMakeLists.txt with its own options, so
everything a preset sets (`BUILD_TESTS`, `SANITIZE`, flags, environment) is lost. Projects made
this way should build in the IDE as they do with `cmake --preset debug`.

## Goals

- A CMake project may choose a configure preset for its builds and another for release builds
  (exports). Cloned and opened projects that have presets get sensible ones automatically.
- NativeForge's compiler, sysroot, packages and `NATIVEFORGE*` variables still reach the build,
  with no change to the project's CMake files.
- "Run tests" works in projects whose tests need their own preset.
- Projects without presets, and projects that already exist, build exactly as before.

## Non-goals

- Generating a `CMakePresets.json` in new projects.
- Running build, test, package or workflow presets as such (their targets, filters and
  environment). NativeForge builds the folder the configure preset set up.

## Approaches

1. **`cmake --preset` plus NativeForge's initial cache (chosen).** CMake applies the preset, then
   the `-C` script, then `-D` options, on every configure. The script can therefore replace what
   must be Android's (compilers) and extend what both sides set (flags), and CMake itself keeps
   expanding macros, `inherits`, `include` and conditions.
2. Translate the preset to `-D` options in Kotlin. Needs a complete copy of CMake's preset rules
   and drifts with each new preset version.
3. Write a `CMakeUserPresets.json` that inherits from the project's presets. It changes the
   user's folder and clashes with a file that is theirs.

## Design

- `core/project` `CMakePresets`: reads `CMakePresets.json`, `CMakeUserPresets.json` and their
  includes, only to list presets, know their build type and which variables they set, and pick
  defaults. It is lenient: what it cannot read is left for CMake to report.
- `ProjectConfig.cmakePreset` (empty: no preset) and `cmakeReleasePreset` (empty: `cmakePreset`
  with `CMAKE_BUILD_TYPE=Release`). `ProjectDetector` fills them in.
- `CMakeBuildSystem` with a preset:

  | Variable | Who wins |
  | --- | --- |
  | compilers, launchers, make program, `NATIVEFORGE*`, compile database | NativeForge |
  | compile, link flags and standard libraries, `CMAKE_PREFIX_PATH` | both: NativeForge's, then the preset's |
  | `CMAKE_BUILD_TYPE`, color diagnostics | the preset when it sets them |
  | the project's `cmakeOptions` | these win over everything, as before |

- Build folder: `build/<preset>`, whatever `binaryDir` says. External projects cannot run programs
  from shared storage, and "Clean build" must know the folder. It matches the usual
  `${sourceDir}/build/${presetName}`, so a `.clangd` such as the template's stays right.
- Generator: the preset's when it is Ninja or Unix Makefiles, else the project's. When the folder
  was configured with another generator or preset, the configure starts over with `--fresh`.
- The configure environment has `NATIVEFORGE`, `NATIVEFORGE_RUNTIME` and `NATIVEFORGE_BUILD_TYPE`,
  so a preset can use `$env{NATIVEFORGE}` in values and conditions.
- "Run tests" builds the chosen preset when a test preset uses it, else the first test preset's
  configure preset.
- Build settings shows the presets when the project has some.
