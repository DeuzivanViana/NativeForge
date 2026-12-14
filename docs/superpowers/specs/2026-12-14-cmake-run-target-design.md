# Choosing the program a CMake project runs

## Why

A CMake project often builds several programs: the application and one or more unit test
executables. The owner asked whether NativeForge can pick which one runs after the build,
and how to run the tests.

Before this change NativeForge built one target (`cmakeTarget`, `main` by default, or
everything for imported projects) and looked for the program at `<build>/<target>`. A target
declared in a subfolder (`add_subdirectory(app)`) or renamed with `OUTPUT_NAME` is not there,
so the build fell back to "the newest ELF in the build folder", which can be a test program.
There was no way to run CTest.

## Goals

* Run the right program: the build finds each target's real output file.
* Let the user choose the program to run, separately from what is built, and remember it.
* Run the project's tests (CTest) from the IDE.

Non-goals: a test explorer UI, per-test results, debugging, Make/Ninja projects (they have no
target model to read).

## Approaches

1. **CMake File API (chosen).** Before configuring, write a `codemodel-v2` query into the
   build folder; after the build, read the reply: every target with its type and output
   paths. Exact for subfolders, `OUTPUT_NAME`, `RUNTIME_OUTPUT_DIRECTORY`; supported since
   CMake 3.14 (the toolchain ships 4.x).
2. Name guessing (`<build>/**/<target>`): cheap, wrong with `OUTPUT_NAME`.
3. Parse `build.ninja` / Makefiles: generator-specific and fragile.

## Design

* `ProjectConfig.runTarget` (new, default empty): the CMake target whose program runs. Empty
  means the build target (`cmakeTarget`); when both are empty, NativeForge picks.
* Build: `cmake --build … --target <cmakeTarget> [<runTarget>]` so the chosen program is
  always built. Empty `cmakeTarget` still builds everything.
* `CMakeFileApi` (core/build): writes the query (client `nativeforge`) and reads the reply into
  `CMakeProgram(name, kind, file, isTest)`. A program is a test when a `CTestTestfile.cmake`
  runs its file, or its name looks like one (`foo_tests`, `test_foo`, `FooTest`).
* `BuildPlan.resolveArtifact`: called by `BuildExecutor` after a successful build. CMake's
  resolver: the named target when the reply has it (a clear error when it does not, or when it
  is the wrong kind for the runtime); with no name, the only program of the right kind, else
  the only non-test one, else the newest, with a line listing the programs. No reply (very old
  CMake): the previous behaviour.
* `BuildRequest.allTargets`: build everything and do not look for a program (used before
  running tests).
* App: menu items "Choose program to run…" (a list of the detected programs, tests marked,
  saved to `runTarget`) and "Run tests (CTest)" (builds all, then opens
  `ctest --test-dir <build> --output-on-failure` in the terminal). Build settings shows the
  run target field for CMake projects.

## Left to the builder

Wording of strings, exact place of the menu items, how the picker looks.
