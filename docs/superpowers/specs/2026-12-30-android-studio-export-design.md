# Export to an Android Studio project

## Goal

Build the APKs and the app bundle of a NativeForge project on a computer, in Android Studio or with `./gradlew`, with everything the
app needs to be the same as NativeForge's own export: hosts, manifest, libraries, flags, launch settings, assets, notices.

## Approaches

1. **A Gradle project with the hosts as source and the libraries downloaded** (chosen). Small zip, every architecture, opens in Android
   Studio, and the owner can change anything in it.
2. The hosts as a prebuilt AAR and the libraries inside the zip. Simpler to write, but the phone only has the libraries of its own
   architecture, and a prebuilt host cannot be read or changed.
3. A script around the finished APK that swaps in the program. Not a project Android Studio can open.

## Decisions

* **No build on the phone.** The export copies and fills in text, so it takes a moment and works without the compiler.
* **Static part packed by the IDE's build**, so hosts, versions and package index always match the IDE that exports.
* **CMake does the rest**, in a script given with `-C`: the project's own `CMakeLists.txt` is not touched. Libraries come from this
  repository at the IDE's commit, then its version's tag, then `main`, always checked by SHA-256.
* **CMake 3.22.1**, the only one the Android Gradle Plugin installs by itself. A project that asks for a newer one gets it named in its
  Gradle file, and its README says how to install it.
* **Make, Ninja and Meson** run as a step of a small CMake project, since Gradle knows only CMake and ndk-build.
* **Slint's compiler** for the computer comes from Slint's releases, pinned by SHA-256.
* **The signing key never goes in the zip**; `keystore.properties` names it on the computer.
* **License**: the files that go into the project are offered under zlib too (`LICENSE.runtime`).
* **No resource shrinking**: Gradle refuses it together with one APK per architecture and a bundle. The app has few resources.

## Limits

The NDK's clang is not the phone's, so machine code differs. Termux packages and Cython are not carried; the export names what is
missing. Make and Ninja need a Unix shell. Slint publishes no compiler for Macs with an Intel processor.

## Checks

JVM tests for each generated file; CI exports examples for every host and build system, builds them with Gradle, and compares manifest,
launch specification, assets and libraries with NativeForge's own APK of the same project.
