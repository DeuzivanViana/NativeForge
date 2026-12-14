# CMake run target Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** CMake projects run the program the user chose (found through the CMake File API) and can run their CTest tests.

**Architecture:** core/build reads the File API reply after the build and resolves the program; the plan carries a resolver the executor calls. The app adds a program picker and a "Run tests" action that opens ctest in the terminal.

**Tech Stack:** Kotlin, kotlinx.serialization JSON, JUnit 4 + kotlin.test, Compose.

**Spec:** `docs/superpowers/specs/2026-12-14-cmake-run-target-design.md`

## Global Constraints

* `core/*` has no Android dependency; every logic change in `core/*` has a JVM test.
* UI strings in `app/src/main/res/values/strings_workspace.xml` (English); core messages English.
* Old `nativeforge.json` files keep loading: new fields have defaults.
* Do not bump the version.

## Review Focus

* No File API reply (configure failed half-way, CMake < 3.14): old behaviour, no crash.
* Reply from an earlier configure with a target that was since removed: the resolver must use the newest index file only.
* `runTarget` names a target that does not exist: the build fails with a message naming the available programs, it does not run another program.
* Runtime needs a shared library but the chosen target is an executable: clear error.
* Artifact paths in the reply may be absolute (`RUNTIME_OUTPUT_DIRECTORY` outside the build folder).

---

### Task 1: File API reader (`core/build/.../system/CMakeFileApi.kt`)

**Interfaces — Produces:**
`data class CMakeProgram(val name: String, val kind: ArtifactKind, val file: File, val isTest: Boolean)`;
`object CMakeFileApi { fun writeQuery(buildDir: File); fun programs(buildDir: File): List<CMakeProgram>? }` (null: no reply).

- [ ] Tests in `CMakeFileApiTest` with reply JSON written by a real CMake 3.28 run (subfolder target with `OUTPUT_NAME`, shared library, utility target, test target referenced from `CTestTestfile.cmake`, absolute artifact path, two index files where the newest wins, no reply → null).
- [ ] Implement; run `./gradlew :core:build:test --configure-on-demand --no-configuration-cache`.

### Task 2: Resolution (`CMakeRunTarget.resolve`) and plan/executor wiring

**Interfaces — Produces:** `sealed interface ArtifactResolution { Found(file, note: String?); Failed(message); Unknown }`;
`BuildPlan.resolveArtifact: (() -> ArtifactResolution)?`; `BuildRequest.allTargets: Boolean = false`; `BuildPlan.requiresArtifact: Boolean = true`;
`ProjectConfig.runTarget: String = ""`; `Toolchain.ctest` (default `File(cmake.parentFile, "ctest")`);
`CMakeBuildSystem.buildDirectory(project, buildType, generator)`, `CMakeBuildSystem.testCommand(toolchain, buildDir): List<String>`.

- [ ] Tests: named target found / missing (message lists programs) / wrong kind; unnamed: single program, single non-test, several non-tests (newest + note), none (Unknown); plan passes `--target main app_tests` for a distinct run target; `allTargets` builds without `--target` and executor does not look for a program; executor uses `Found` and prints the note.
- [ ] Implement, run the module tests, commit.

### Task 3: App

- [ ] `WorkspaceBuild`: `programs()` reads `CMakeFileApi.programs` on io; `runTests(onReady)` builds with `allTargets` and returns the build folder.
- [ ] `ProgramRunner.runTests(context, container, project, buildDir)` opens ctest in the terminal.
- [ ] Menu items + `RunTargetDialog` (radio list, "Automatic" entry, tests marked), `WorkspaceCommand` entries, Build settings field.
- [ ] Docs: ARCHITECTURE/ROADMAP Unreleased line. Commit, push, PR (CI builds the app).
