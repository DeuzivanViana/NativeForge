#!/usr/bin/env bash
# Builds the Android-targeted graphics libraries bundled with the IDE
# (SDL3, raylib, SFML, LVGL, Allegro, native_app_glue, EGL/GLES headers) with the NDK, packages each one as a
# NativeForge "isolated" package and writes the index the IDE reads.
#
# Output: app/bundled-packages/{index.json,<arch>/<name>-<version>.tar.xz}
#
# Usage: packages/build-android-libs.sh [abi...]   (default: arm64-v8a armeabi-v7a x86_64)
#        ONLY="sdl2 imgui" packages/build-android-libs.sh   builds just those packages (and their
#        satellites) and merges them into the existing index, leaving the other archives untouched
# Env:   ANDROID_HOME (SDK with NDK 27.2.12479018 and CMake 3.31.6), ANDROID_NDK_HOME (another NDK r27c path),
#        WORK_DIR (default: build/android-libs),
#        PACKAGE_ONLY=1 to repack a previous build, FETCH_ONLY=1 to only download sources
#
# Keep SDL3_VERSION in sync with the SDL Java glue in
# feature/runner/src/main/java/org/libsdl/app/ (SDL refuses to start on a mismatch).
#
# Sources come from the Ubuntu archive (upstream tarballs) because it is a stable,
# checksummed mirror; files Debian strips from those tarballs are fetched from the
# upstream repositories at the same tag.
set -euo pipefail

REPO=$(cd "$(dirname "$0")/.." && pwd)
SDK=${ANDROID_HOME:?set ANDROID_HOME}
NDK=${ANDROID_NDK_HOME:-$SDK/ndk/27.2.12479018}
# SFML 3.1 needs CMake 3.28 or newer; CMake 4 refuses the older minimums of libvorbis and others.
export PATH=$SDK/cmake/3.31.6/bin:$PATH
LLVM=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
WORK=${WORK_DIR:-$REPO/build/android-libs}
SRC=$WORK/src
OUT=$REPO/app/bundled-packages
API=24
JOBS=$(nproc)
ABIS=${*:-arm64-v8a armeabi-v7a x86_64}

SDL3_VERSION=3.4.22
RAYLIB_VERSION=6.2
SFML_VERSION=3.1.0
# Linked into SFML 3.1 (network: TLS and SFTP; graphics: text shaping and bidirectional text).
MBEDTLS_VERSION=3.6.8
LIBSSH2_VERSION=1.11.1
WHISPER_VERSION=1.9.6
WHISPER_COMMIT=96ec4d9823e9d0211944172da35f9f29134af990
HARFBUZZ_VERSION=15.2.0
SHEENBIDI_VERSION=3.1.0
SHEENBIDI_COMMIT=ad1e91b4fc0f70480bd817931c05699837b1b7fb
FREETYPE_VERSION=2.15.0
OGG_VERSION=1.3.6
VORBIS_VERSION=1.3.7
FLAC_VERSION=1.5.0
SDL3_IMAGE_VERSION=3.4.10
SDL3_TTF_VERSION=3.2.2
SDL3_MIXER_VERSION=3.2.6
BOX2D_VERSION=3.2.0
BOX2D_COMMIT=178495ba35695aefe9c321e569d2277f06db3b90
BOX3D_VERSION=0.1.0
LUA_VERSION=5.5.1
GLM_VERSION=1.0.3
GLM_COMMIT=8d1fd52e5ab5590e2c81768ace50c72bae28f2ed
JSON_VERSION=3.12.0
RAYGUI_VERSION=5.0
ENTT_VERSION=4.0.0
FLECS_VERSION=4.2.0
STB_COMMIT=6b5799bae8a1fe3792691ef4b72ae26434c3e799
MINIAUDIO_VERSION=0.11.26
SDL2_VERSION=2.32.10
SDL2_IMAGE_VERSION=2.8.12
SDL2_TTF_VERSION=2.24.0
SDL2_MIXER_VERSION=2.8.2
IMGUI_VERSION=1.93.1
IMGUI_COMMIT=1ddd7ee13d12cf2663ca175141e38398fab39711
LVGL_VERSION=9.6.0
# NativeForge's own C and C++ access to Android's Java APIs (packages/android-bridge).
ANDROID_BRIDGE_VERSION=1.4.0
LVGL_COMMIT=80ca777e37a2b176770726a02e07a6fb79ef0b39
SQLITE_VERSION=3.55.0
SQLITE_COMMIT=65ceee7c97b1ec3db2c2e76a78f3c254abc1d473
NCURSES_VERSION=6.6+20260608
SLINT_VERSION=1.19.1
SLINT_COMMIT=5d235f5fbf237c74d18c1c6af4dd1821fe46acd0
# Slint is written in Rust: this toolchain (installed with rustup) builds it.
RUST_VERSION=1.97.0
ALLEGRO_VERSION=5.2.11.3
LIBJPEG_TURBO_VERSION=3.2.1
# Ubuntu's libpng orig tarball (1.6.50) predates several security fixes that only live in
# Debian's patches, so libpng comes from its release tag (checked against the commit).
LIBPNG_VERSION=1.6.59
LIBPNG_COMMIT=cd952f49f95bb27154ae77dbb103032d95f6e580
# Pure-Python build tools, run on the phone with Termux's python (Termux has no package for
# them). Source tarballs from PyPI; both run straight from their source tree.
MESON_VERSION=1.12.1
CYTHON_VERSION=3.3.2
PYPI=https://files.pythonhosted.org/packages/source
# CPython for WebAssembly (WASI), linked into programs exported to the web. The release tag,
# checked against its commit, built with the wasi-sdk release that CPython 3.14 supports.
PYTHON_WASI_VERSION=3.14.9
PYTHON_WASI_COMMIT=ead82c07db1f111d613926ed1b6667411d768125
WASI_SDK_VERSION=24
# Packages built by ONLY=... runs (names as in the index); empty means everything.
ONLY=${ONLY:-}
wanted() { [ -z "$ONLY" ] || [[ " $ONLY " == *" $1 "* ]]; }
UBUNTU=https://archive.ubuntu.com/ubuntu/pool
RAW=https://raw.githubusercontent.com
BOX3D_COMMIT=8441b4a06d6d09dcfb0b0f704df4d847d1437b92
SUMS=$REPO/packages/sources.sha256

# Every downloaded file must match its SHA-256 in packages/sources.sha256.
verify() { # path relative to $SRC
  local expected
  expected=$(awk -v f="$1" '$2 == f { print $1 }' "$SUMS")
  [ -n "$expected" ] || { echo "No SHA-256 for $1 in $SUMS" >&2; exit 1; }
  echo "$expected  $SRC/$1" | sha256sum -c --quiet - || { echo "SHA-256 mismatch: $1" >&2; exit 1; }
}

# The Ubuntu pool drops a version once no release publishes it any more (a newer upload
# supersedes it), so a pinned pool URL can start to answer 404. Launchpad keeps every file
# ever published in the archive at a permanent URL by file name; the SHA-256 check below
# still applies to whatever comes from there.
LAUNCHPAD_FILES=https://launchpad.net/ubuntu/+archive/primary/+files

download() { # url path-relative-to-$SRC
  if [ ! -f "$SRC/$2" ]; then
    mkdir -p "$(dirname "$SRC/$2")"
    if ! curl -sSfL --retry 3 -o "$SRC/$2.part" "$1"; then
      case $1 in
        "$UBUNTU"/*)
          echo "Not in the Ubuntu pool any more, trying Launchpad: $(basename "$1")" >&2
          curl -sSfL --retry 3 -o "$SRC/$2.part" "$LAUNCHPAD_FILES/$(basename "$1")" ||
            { echo "Download failed: $1 (and $LAUNCHPAD_FILES/$(basename "$1"))" >&2; exit 1; } ;;
        *) echo "Download failed: $1" >&2; exit 1 ;;
      esac
    fi
    mv "$SRC/$2.part" "$SRC/$2"
  fi
  verify "$2"
}

fetch() { # url dir
  local name; name=$(basename "$1")
  download "$1" "$name"
  [ -d "$SRC/$2" ] || tar -xf "$SRC/$name" -C "$SRC"
}

# Sources that are not in the Ubuntu archive (or only in an older version): shallow clone of
# the release tag, checked against its commit.
clone_tag() { # url tag dir commit
  [ -d "$SRC/$3" ] || git -c advice.detachedHead=false clone -q --depth 1 --branch "$2" "$1" "$SRC/$3"
  [ "$(git -C "$SRC/$3" rev-parse HEAD)" = "$4" ] || { echo "$1 tag $2 is not commit $4" >&2; exit 1; }
}

fetch_new_sources() {
  fetch "$UBUNTU/main/f/freetype/freetype_${FREETYPE_VERSION}+dfsg.orig.tar.xz" "freetype-$FREETYPE_VERSION"
  fetch "$UBUNTU/main/libs/libsdl2/libsdl2_${SDL2_VERSION}+dfsg.orig.tar.gz" "SDL2-$SDL2_VERSION"
  fetch "$UBUNTU/universe/libs/libsdl2-image/libsdl2-image_${SDL2_IMAGE_VERSION}+dfsg.orig.tar.gz" "SDL2_image-$SDL2_IMAGE_VERSION"
  fetch "$UBUNTU/universe/libs/libsdl2-ttf/libsdl2-ttf_${SDL2_TTF_VERSION}+dfsg.orig.tar.gz" "SDL2_ttf-$SDL2_TTF_VERSION"
  fetch "$UBUNTU/universe/libs/libsdl2-mixer/libsdl2-mixer_${SDL2_MIXER_VERSION}+dfsg.orig.tar.gz" "SDL2_mixer-$SDL2_MIXER_VERSION"
  clone_tag https://github.com/ocornut/imgui "v$IMGUI_VERSION" "imgui-$IMGUI_VERSION" "$IMGUI_COMMIT"
  # SQLite's canonical source tree (the official GitHub mirror carries manifest and manifest.uuid).
  clone_tag https://github.com/sqlite/sqlite "version-$SQLITE_VERSION" "sqlite3-$SQLITE_VERSION" "$SQLITE_COMMIT"
  # flecs' single-file distribution (distr/flecs.c and flecs.h) at the release tag.
  local f
  for f in distr/flecs.c distr/flecs.h LICENSE; do
    download "$RAW/SanderMertens/flecs/v$FLECS_VERSION/$f" "headers/flecs-$(basename "$f")"
  done
  fetch "$UBUNTU/main/n/ncurses/ncurses_${NCURSES_VERSION}.orig.tar.gz" "ncurses-${NCURSES_VERSION/+/-}"
  # minimp3 (CC0), removed from the Debian SDL2_mixer tarball.
  local mp3=$SRC/SDL2_mixer-$SDL2_MIXER_VERSION/src/codecs/minimp3
  mkdir -p "$mp3"
  for f in minimp3.h minimp3_ex.h LICENSE; do
    download "$RAW/libsdl-org/SDL_mixer/release-$SDL2_MIXER_VERSION/src/codecs/minimp3/$f" \
      "SDL2_mixer-$SDL2_MIXER_VERSION/src/codecs/minimp3/$f"
  done
  fetch_lvgl
  if wanted slint; then fetch_slint; fi
  if wanted allegro; then fetch_allegro; fi
}

# LVGL is not in the Ubuntu archive: shallow clone of the release tag, checked against its commit.
fetch_lvgl() {
  local L=$SRC/lvgl-$LVGL_VERSION
  [ -d "$L" ] || git -c advice.detachedHead=false clone -q --depth 1 --branch "v$LVGL_VERSION" \
    https://github.com/lvgl/lvgl "$L"
  [ "$(git -C "$L" rev-parse HEAD)" = "$LVGL_COMMIT" ] ||
    { echo "LVGL tag v$LVGL_VERSION is not commit $LVGL_COMMIT" >&2; exit 1; }
  # Upstream bug: finger positions are divided by the zoom twice (hor_res is already the
  # zoomed-out size), so touches land in the wrong place when lv_sdl_window_set_zoom() is used.
  sed -i 's|event->tfinger\.\([xy]\) / zoom)|event->tfinger.\1)|' "$L/src/drivers/sdl/lv_sdl_mouse.c"
}

# Slint is not in the Ubuntu archive: shallow clone of the release tag, checked against its commit.
# Its Rust crates come from crates.io, pinned with their SHA-256 sums by Slint's own Cargo.lock.
fetch_slint() {
  local L=$SRC/slint-$SLINT_VERSION
  command -v rustup >/dev/null || { echo "Slint needs rustup (https://rustup.rs)" >&2; exit 1; }
  rustup toolchain install "$RUST_VERSION" --profile minimal --no-self-update \
    --target aarch64-linux-android,armv7-linux-androideabi,x86_64-linux-android >/dev/null 2>&1
  [ -d "$L" ] || git -c advice.detachedHead=false clone -q --depth 1 --branch "v$SLINT_VERSION" \
    https://github.com/slint-ui/slint "$L"
  [ "$(git -C "$L" rev-parse HEAD)" = "$SLINT_COMMIT" ] ||
    { echo "Slint tag v$SLINT_VERSION is not commit $SLINT_COMMIT" >&2; exit 1; }
  grep -q "NativeForge" "$L/api/cpp/lib.rs" && return
  cargo +"$RUST_VERSION" fetch --locked --manifest-path "$L/Cargo.toml" >/dev/null
  # Programs bring their own platform (slint_nativeforge.h on SDL3), so slint-cpp drops the
  # android-activity backend, which needs Skia (prebuilt binaries or a long build) and Java.
  python3 - "$L" <<'PY2'
import pathlib, re, sys
root = pathlib.Path(sys.argv[1])
cargo = root / "api/cpp/Cargo.toml"
text = cargo.read_text().replace('  "i-slint-backend-selector/backend-android-activity",\n', '')
text = re.sub(r"\[target\.'cfg\(target_os = \"android\"\)'\.dependencies\]\ni-slint-backend-android-activity = [^\n]*\n\n", "", text)
assert "android-activity" not in text, "api/cpp/Cargo.toml changed upstream"
cargo.write_text(text)
lib = root / "api/cpp/lib.rs"
old = '#[cfg(target_os = "android")]\nmod android {'
assert old in lib.read_text(), "api/cpp/lib.rs changed upstream"
lib.write_text(lib.read_text().replace(old, '#[cfg(any())] // NativeForge: programs register their own platform\nmod android {'))
PY2
}

# Allegro 5 and the image and audio libraries its add-ons link statically. Allegro's own
# Android port needs its Java activity; NativeForge builds Allegro's SDL2 backend instead, so
# programs run in the SDL2 host. Patches: the CMake files keep Android's Java port out
# when ALLEGRO_SDL is on, and allegro5/allegro.h renames main() to SDL_main as SDL.h does.
fetch_allegro() {
  local A=$SRC/allegro5-$ALLEGRO_VERSION
  fetch "$UBUNTU/universe/a/allegro5/allegro5_${ALLEGRO_VERSION}+dfsg.orig.tar.gz" "allegro5-$ALLEGRO_VERSION"
  # Ubuntu still has 3.1; the release tarball comes from the project's GitHub release.
  fetch "https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/$LIBJPEG_TURBO_VERSION/libjpeg-turbo-$LIBJPEG_TURBO_VERSION.tar.gz" "libjpeg-turbo-$LIBJPEG_TURBO_VERSION"
  fetch "$UBUNTU/main/libo/libogg/libogg_${OGG_VERSION}.orig.tar.xz" "libogg-$OGG_VERSION"
  fetch "$UBUNTU/main/libv/libvorbis/libvorbis_${VORBIS_VERSION}.orig.tar.gz" "libvorbis-$VORBIS_VERSION"
  fetch "$UBUNTU/main/f/flac/flac_${FLAC_VERSION}+ds.orig.tar.xz" "flac-$FLAC_VERSION"
  # Generated files removed from the Debian tarball, from the upstream tag.
  for f in src/convert.c src/scanline_drawers.inc include/allegro5/internal/aintern_convert.h \
           include/allegro5/opengl/GLext/{gl,glx,wgl}_ext_alias.h addons/audio/kcm_mixer_helpers.inc; do
    download "$RAW/liballeg/allegro5/$ALLEGRO_VERSION/$f" "allegro5-$ALLEGRO_VERSION/$f"
  done
  local P=$SRC/libpng-$LIBPNG_VERSION
  [ -d "$P" ] || git -c advice.detachedHead=false clone -q --depth 1 --branch "v$LIBPNG_VERSION" \
    https://github.com/pnggroup/libpng "$P"
  [ "$(git -C "$P" rev-parse HEAD)" = "$LIBPNG_COMMIT" ] ||
    { echo "libpng tag v$LIBPNG_VERSION is not commit $LIBPNG_COMMIT" >&2; exit 1; }
  grep -q "NativeForge" "$A/src/sdl/sdl_joystick.c" && return
  python3 - "$A" <<'PY2'
import pathlib, sys
root = pathlib.Path(sys.argv[1])
def patch(rel, old, new):
    f = root / rel
    text = f.read_text()
    assert text.count(old) == 1, rel + " changed upstream"
    f.write_text(text.replace(old, new))
# With ALLEGRO_SDL the platform is SDL, not Allegro's Java-based Android port.
patch("CMakeLists.txt", "   set(ALLEGRO_ANDROID 1)\n",
      "   if(NOT ALLEGRO_SDL) # NativeForge: the SDL backend replaces the Java port\n      set(ALLEGRO_ANDROID 1)\n   endif()\n")
patch("CMakeLists.txt", "    list(APPEND LIBRARY_SOURCES ${ALLEGRO_SRC_ANDROID_FILES})\n",
      "    if(NOT ALLEGRO_SDL)\n        list(APPEND LIBRARY_SOURCES ${ALLEGRO_SRC_ANDROID_FILES})\n    endif()\n")
patch("CMakeLists.txt", "    list(APPEND ALLEGRO_PUBLIC_HEADERS ${ALLEGRO_INCLUDE_ALLEGRO_ANDROID_FILES})\n",
      "    if(NOT ALLEGRO_SDL)\n        list(APPEND ALLEGRO_PUBLIC_HEADERS ${ALLEGRO_INCLUDE_ALLEGRO_ANDROID_FILES})\n    endif()\n")
patch("CMakeLists.txt", "if(ANDROID)\n    include(AndroidApp)\n", "if(ANDROID AND NOT ALLEGRO_SDL)\n    include(AndroidApp)\n")
# The SDL2 host calls SDL_main: programs get SDL2's rename of main(), as with #include <SDL.h>.
patch("include/allegro5/platform/allegro_sdl_config.h", '#define ALLEGRO_PLATFORM_STR "SDL"\n',
      '#define ALLEGRO_PLATFORM_STR "SDL"\n\n'
      '/* NativeForge: programs run in the SDL2 host, which calls SDL_main. SDL_main.h renames\n'
      ' * main(int argc, char **argv) to SDL_main, as #include <SDL.h> does in SDL2 programs. */\n'
      '#if defined(__ANDROID__) && !defined(ALLEGRO_LIB_BUILD)\n#include "SDL_main.h"\n#endif\n')
# SDL2 on Android reports the accelerometer as a joystick, so joystick events arrive even when
# the program never called al_install_joystick(). Allegro 5.2.10 then locked a NULL event
# source; 5.2.11 looks the joystick up in an empty list and reads through the NULL it gets.
# Either way the program died with SIGSEGV on its first al_wait_for_event(). Events for a
# joystick Allegro has not opened (also one plugged in before al_reconfigure_joysticks())
# are now dropped.
J = "src/sdl/sdl_joystick.c"
patch(J, "      if (joy->id == id)\n         return joy;\n   }\n   ASSERT(false);\n   return NULL;\n}\n\nstatic ALLEGRO_JOYSTICK_SDL *get_or_insert_joystick",
      "      if (joy->id == id)\n         return joy;\n   }\n"
      "   return NULL; /* NativeForge: a joystick Allegro did not open */\n}\n\nstatic ALLEGRO_JOYSTICK_SDL *get_or_insert_joystick")
patch(J, "void _al_sdl_joystick_event(SDL_Event *e)\n{\n",
      "void _al_sdl_joystick_event(SDL_Event *e)\n{\n"
      "   /* NativeForge: ignore joystick events unless al_install_joystick() was called. */\n"
      "   if (!al_get_joystick_event_source())\n      return;\n")
import re
f = root / J
text = f.read_text()
lookup = re.compile(r"(\n( +)ALLEGRO_JOYSTICK_SDL \*joy = get_joystick\(e->\w+\.which\);\n)")
assert len(lookup.findall(text)) == 5, J + " changed upstream"
f.write_text(lookup.sub(lambda m: m.group(1) + m.group(2) + "if (!joy)\n" + m.group(2) + "   return;\n", text))
PY2
}

# Mbed TLS as a package of its own, in another folder than SFML's copy, which SFML's patch changes. What differs
# from Mbed TLS's defaults: threads may share a TLS configuration, and the self tests stay out.
MBEDTLS_URL=https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$MBEDTLS_VERSION/mbedtls-$MBEDTLS_VERSION.tar.bz2
fetch_mbedtls() {
  local dir=$SRC/mbedtls-package
  download "$MBEDTLS_URL" "mbedtls-$MBEDTLS_VERSION.tar.bz2"
  [ -f "$dir/.configured" ] && return
  rm -rf "$dir"; mkdir -p "$dir"
  tar -xf "$SRC/mbedtls-$MBEDTLS_VERSION.tar.bz2" -C "$dir" --strip-components=1
  config() { python3 "$dir/scripts/config.py" -f "$dir/include/mbedtls/mbedtls_config.h" "$@"; }
  config set MBEDTLS_THREADING_C
  config set MBEDTLS_THREADING_PTHREAD
  config unset MBEDTLS_SELF_TEST
  touch "$dir/.configured"
}

fetch_sources() {
  mkdir -p "$SRC"
  fetch_python_tools
  only_python_tools && return
  [ "$ONLY" = android-bridge ] && return  # its sources are in this repository
  if wanted mbedtls; then fetch_mbedtls; fi
  [ "$ONLY" = mbedtls ] && return
  if wanted whisper; then
    clone_tag https://github.com/ggml-org/whisper.cpp "v$WHISPER_VERSION" "whisper-$WHISPER_VERSION" "$WHISPER_COMMIT"
    # Whisper asks whether to stop only once it has listened to 30 seconds, which a slow phone needs a minute for.
    git -C "$SRC/whisper-$WHISPER_VERSION" diff --quiet &&
      git -C "$SRC/whisper-$WHISPER_VERSION" apply "$REPO/packages/whisper/cancel.patch"
  fi
  [ "$ONLY" = whisper ] && return
  fetch_new_sources
  [ -n "$ONLY" ] && return
  # Debian repacked 3.4.22 a second time (+ds2).
  fetch "$UBUNTU/main/libs/libsdl3/libsdl3_${SDL3_VERSION}+ds2.orig.tar.xz" "SDL3-$SDL3_VERSION"
  fetch "$UBUNTU/universe/r/raylib/raylib_${RAYLIB_VERSION}+ds.orig.tar.xz" "raylib"
  fetch "$UBUNTU/universe/libs/libsfml/libsfml_${SFML_VERSION}+dfsg.orig.tar.xz" "SFML-$SFML_VERSION"
  # The SFML tarball unpacks to SFML-SFML-<commit>.
  [ -d "$SRC/SFML-$SFML_VERSION" ] || mv "$SRC"/SFML-SFML-* "$SRC/SFML-$SFML_VERSION"
  fetch "$UBUNTU/main/f/freetype/freetype_${FREETYPE_VERSION}+dfsg.orig.tar.xz" "freetype-$FREETYPE_VERSION"
  fetch "$UBUNTU/main/libo/libogg/libogg_${OGG_VERSION}.orig.tar.xz" "libogg-$OGG_VERSION"
  fetch "$UBUNTU/main/libv/libvorbis/libvorbis_${VORBIS_VERSION}.orig.tar.gz" "libvorbis-$VORBIS_VERSION"
  fetch "$UBUNTU/main/f/flac/flac_${FLAC_VERSION}+ds.orig.tar.xz" "flac-$FLAC_VERSION"
  fetch "$UBUNTU/universe/libs/libsdl3-image/libsdl3-image_${SDL3_IMAGE_VERSION}+ds.orig.tar.xz" "SDL3_image-$SDL3_IMAGE_VERSION"
  fetch "$UBUNTU/universe/libs/libsdl3-ttf/libsdl3-ttf_${SDL3_TTF_VERSION}+ds.orig.tar.xz" "SDL3_ttf-$SDL3_TTF_VERSION"
  fetch "$UBUNTU/universe/libs/libsdl3-mixer/libsdl3-mixer_${SDL3_MIXER_VERSION}+ds.orig.tar.xz" "SDL3_mixer-$SDL3_MIXER_VERSION"
  # Box2D 3 and GLM 1.0.3 are newer than the Ubuntu archive.
  clone_tag https://github.com/erincatto/box2d "v$BOX2D_VERSION" "box2d-$BOX2D_VERSION" "$BOX2D_COMMIT"
  fetch "$UBUNTU/main/l/lua${LUA_VERSION%.*}/lua${LUA_VERSION%.*}_${LUA_VERSION}.orig.tar.gz" "lua-$LUA_VERSION"
  clone_tag https://github.com/g-truc/glm "$GLM_VERSION" "glm-$GLM_VERSION" "$GLM_COMMIT"
  fetch "$UBUNTU/main/n/nlohmann-json3/nlohmann-json3_${JSON_VERSION}.orig.tar.gz" "json-$JSON_VERSION"
  # Single-header libraries straight from their repositories, pinned to a tag or commit.
  mkdir -p "$SRC/headers"
  raw() { download "$RAW/$1" "headers/$2"; }
  raw "raysan5/raygui/$RAYGUI_VERSION/src/raygui.h" raygui.h
  raw "raysan5/raygui/$RAYGUI_VERSION/LICENSE" raygui-LICENSE
  raw "skypjack/entt/v$ENTT_VERSION/single_include/entt/entt.hpp" entt.hpp
  raw "skypjack/entt/v$ENTT_VERSION/LICENSE" entt-LICENSE
  raw "mackron/miniaudio/$MINIAUDIO_VERSION/miniaudio.h" miniaudio.h
  raw "mackron/miniaudio/$MINIAUDIO_VERSION/LICENSE" miniaudio-LICENSE
  for f in stb_image.h stb_image_write.h stb_truetype.h stb_rect_pack.h stb_vorbis.c stb_perlin.h stb_ds.h LICENSE; do
    raw "nothings/stb/$STB_COMMIT/$f" "stb-$f"
  done
  # stb moved stb_sprintf.h to deprecated/ in Nov 2026 (it still works and stays bundled).
  raw "nothings/stb/$STB_COMMIT/deprecated/stb_sprintf.h" stb-stb_sprintf.h
  # Box3D is not in any distribution archive yet: shallow clone of the release tag.
  [ -d "$SRC/box3d-$BOX3D_VERSION" ] || git -c advice.detachedHead=false clone -q --depth 1 \
    --branch "v$BOX3D_VERSION" https://github.com/erincatto/box3d "$SRC/box3d-$BOX3D_VERSION"
  [ "$(git -C "$SRC/box3d-$BOX3D_VERSION" rev-parse HEAD)" = "$BOX3D_COMMIT" ] ||
    { echo "Box3D tag v$BOX3D_VERSION is not commit $BOX3D_COMMIT" >&2; exit 1; }
  # The raylib tarball unpacks to raysan5-raylib-<commit>.
  [ -d "$SRC/raylib" ] || mv "$SRC"/raysan5-raylib-* "$SRC/raylib"
  # Headers removed from the Debian SFML tarball.
  local sfml=$SRC/SFML-$SFML_VERSION/extlibs/headers
  for f in stb_image/stb_image.h stb_image/stb_image_write.h miniaudio/miniaudio.h miniaudio/miniaudio.c qoi/qoi.h; do
    mkdir -p "$sfml/$(dirname $f)"
    download "$RAW/SFML/SFML/$SFML_VERSION/extlibs/headers/$f" "SFML-$SFML_VERSION/extlibs/headers/$f"
  done
  # SFML 3.1's own dependencies, from their release tarballs (SheenBidi from its tag). SFML's
  # patch scripts (tools/<name>/Patch*.cmake) are applied as its FetchContent build would.
  fetch "$MBEDTLS_URL" "mbedtls-$MBEDTLS_VERSION"
  fetch "https://github.com/libssh2/libssh2/releases/download/libssh2-$LIBSSH2_VERSION/libssh2-$LIBSSH2_VERSION.tar.xz" "libssh2-$LIBSSH2_VERSION"
  fetch "https://github.com/harfbuzz/harfbuzz/releases/download/$HARFBUZZ_VERSION/harfbuzz-$HARFBUZZ_VERSION.tar.xz" "harfbuzz-$HARFBUZZ_VERSION"
  clone_tag https://github.com/Tehreer/SheenBidi "v$SHEENBIDI_VERSION" "SheenBidi-$SHEENBIDI_VERSION" "$SHEENBIDI_COMMIT"
  local tools=$SRC/SFML-$SFML_VERSION/tools
  if [ ! -f "$SRC/mbedtls-$MBEDTLS_VERSION/include/mbedtls/threading_alt.h" ]; then
    cmake -DMBEDTLS_DIR="$SRC/mbedtls-$MBEDTLS_VERSION" -P "$tools/mbedtls/PatchMbedTLS.cmake"
    # SFML's libssh2 script targets a later commit; its one source fix: copy the error message
    # instead of keeping a pointer to a stack buffer.
    sed -i 's/return _libssh2_error(session, LIBSSH2_ERROR_FILE, buf);/return _libssh2_error_flags(session, LIBSSH2_ERROR_FILE, buf, LIBSSH2_ERR_FLAG_DUP);/' \
      "$SRC/libssh2-$LIBSSH2_VERSION/src/mbedtls.c"
    cmake -DSHEENBIDI_DIR="$SRC/SheenBidi-$SHEENBIDI_VERSION" -P "$tools/sheenbidi/PatchSheenBidi.cmake"
  fi
}

common() {
  echo -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake -DANDROID_ABI=$1 \
    -DANDROID_PLATFORM=android-$API -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release -GNinja \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON
}

cmk() { # src build-dir cmake-args...
  local src=$1 bld=$2; shift 2
  cmake -S "$src" -B "$bld" "$@" >"$bld.log" 2>&1 || { tail -30 "$bld.log"; exit 1; }
  cmake --build "$bld" -j"$JOBS" >>"$bld.log" 2>&1 || { grep -m5 -A8 "FAILED:" "$bld.log"; exit 1; }
}

triple() {
  case $1 in
    arm64-v8a) echo aarch64-linux-android ;; armeabi-v7a) echo armv7a-linux-androideabi ;;
    x86_64) echo x86_64-linux-android ;; x86) echo i686-linux-android ;;
  esac
}

# Static libraries other packages link in, installed into the ABI's deps prefix.
build_freetype() { # abi
  local abi=$1 B=$WORK/build/$1 D=$WORK/build/$1/deps
  [ -f "$D/lib/libfreetype.a" ] && return
  mkdir -p "$B"
  cmk "$SRC/freetype-$FREETYPE_VERSION" "$B/freetype" $(common $abi) -DBUILD_SHARED_LIBS=OFF \
    -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON \
    -DFT_DISABLE_BROTLI=ON -DCMAKE_INSTALL_PREFIX="$D"
  cmake --install "$B/freetype" >/dev/null
}

# Ogg, Vorbis and FLAC (static). FLAC 1.5's fseeko check fails on 32-bit ARM, although API 24
# has fseeko (with a 64-bit off_t), so the result is given.
build_xiph() { # abi
  local abi=$1 B=$WORK/build/$1 D=$WORK/build/$1/deps
  [ -f "$D/lib/libFLAC.a" ] && return
  mkdir -p "$B"
  cmk "$SRC/libogg-$OGG_VERSION" "$B/ogg" $(common $abi) -DBUILD_SHARED_LIBS=OFF -DINSTALL_DOCS=OFF \
    -DCMAKE_INSTALL_PREFIX="$D"
  cmake --install "$B/ogg" >/dev/null
  cmk "$SRC/libvorbis-$VORBIS_VERSION" "$B/vorbis" $(common $abi) -DBUILD_SHARED_LIBS=OFF \
    -DCMAKE_PREFIX_PATH="$D" -DCMAKE_FIND_ROOT_PATH="$D" -DCMAKE_INSTALL_PREFIX="$D"
  cmake --install "$B/vorbis" >/dev/null
  cmk "$SRC/flac-$FLAC_VERSION" "$B/flac" $(common $abi) -DBUILD_SHARED_LIBS=OFF -DBUILD_CXXLIBS=OFF \
    -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DBUILD_DOCS=OFF -DINSTALL_MANPAGES=OFF \
    -DWITH_OGG=ON -DWITH_FORTIFY_SOURCE=OFF -DWITH_STACK_PROTECTOR=OFF -DHAVE_FSEEKO=1 \
    -DCMAKE_PREFIX_PATH="$D" -DCMAKE_FIND_ROOT_PATH="$D" -DCMAKE_INSTALL_PREFIX="$D"
  cmake --install "$B/flac" >/dev/null
}

# Mbed TLS, libssh2 and HarfBuzz (static), linked into SFML's shared libraries. Mbed TLS is
# configured by SFML's patch (threading through SFML's own mutexes); HarfBuzz gets the same
# feature switches SFML sets when it builds HarfBuzz itself.
build_sfml_deps() { # abi
  local abi=$1 B=$WORK/build/$1 D=$WORK/build/$1/deps
  [ -f "$D/lib/libharfbuzz.a" ] && return
  mkdir -p "$B"
  cmk "$SRC/mbedtls-$MBEDTLS_VERSION" "$B/mbedtls" $(common $abi) -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF \
    -DMBEDTLS_FATAL_WARNINGS=OFF -DGEN_FILES=OFF -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DUSE_STATIC_MBEDTLS_LIBRARY=ON \
    -DCMAKE_INSTALL_PREFIX="$D"
  cmake --install "$B/mbedtls" >/dev/null
  cmk "$SRC/libssh2-$LIBSSH2_VERSION" "$B/libssh2" $(common $abi) -DCRYPTO_BACKEND=mbedTLS -DBUILD_SHARED_LIBS=OFF \
    -DBUILD_STATIC_LIBS=ON -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DLIBSSH2_BUILD_DOCS=OFF -DLIBSSH2_NO_DEPRECATED=ON \
    -DENABLE_ZLIB_COMPRESSION=OFF -DCMAKE_PREFIX_PATH="$D" -DCMAKE_FIND_ROOT_PATH="$D" -DCMAKE_INSTALL_PREFIX="$D"
  cmake --install "$B/libssh2" >/dev/null
  local hb_off="HB_DISABLE_DEPRECATED HB_NO_ATEXIT HB_NO_BORING_EXPANSION HB_NO_BUFFER_MESSAGE HB_NO_BUFFER_SERIALIZE"
  hb_off="$hb_off HB_NO_BUFFER_VERIFY HB_NO_BITMAP HB_NO_DRAW HB_NO_ERRNO HB_NO_GETENV HB_NO_MT HB_NO_PAINT HB_NO_SETLOCALE HB_OPTIMIZE_SIZE"
  cmk "$SRC/harfbuzz-$HARFBUZZ_VERSION" "$B/harfbuzz" $(common $abi) -DBUILD_SHARED_LIBS=OFF -DHB_HAVE_FREETYPE=ON \
    -DHB_BUILD_SUBSET=OFF -DHB_BUILD_UTILS=OFF -DHB_BUILD_RASTER=OFF -DHB_BUILD_VECTOR=OFF -DHB_BUILD_GPU=OFF \
    -DHB_HAVE_GLIB=OFF -DHB_HAVE_ICU=OFF -DHB_HAVE_GOBJECT=OFF -DHB_HAVE_INTROSPECTION=OFF \
    -DCMAKE_CXX_FLAGS="$(printf -- '-D%s ' $hb_off)" \
    -DCMAKE_PREFIX_PATH="$D" -DCMAKE_FIND_ROOT_PATH="$D" -DCMAKE_INSTALL_PREFIX="$D"
  cmake --install "$B/harfbuzz" >/dev/null
}

build_abi() {
  local abi=$1 B=$WORK/build/$1 S=$WORK/stage/$1 D=$WORK/build/$1/deps
  mkdir -p "$B" "$S"
  echo "== $abi"
  if [ ! -f "$S/sdl3/lib/libSDL3.so" ]; then
    cmk "$SRC/SDL3-$SDL3_VERSION" "$B/sdl3" $(common $abi) -DSDL_SHARED=ON -DSDL_STATIC=OFF \
      -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_ANDROID_JAR=OFF -DCMAKE_INSTALL_PREFIX="$S/sdl3" \
      -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,max-page-size=16384"
    cmake --install "$B/sdl3" --strip >/dev/null
  fi
  if [ ! -f "$S/raylib/lib/libraylib.a" ]; then
    cmk "$SRC/raylib" "$B/raylib" $(common $abi) -DPLATFORM=Android -DBUILD_EXAMPLES=OFF \
      -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX="$S/raylib"
    cmake --install "$B/raylib" >/dev/null
    "$LLVM/llvm-strip" --strip-debug "$S/raylib/lib/libraylib.a"
  fi
  if [ ! -f "$S/native-app-glue/lib/libnative_app_glue.a" ]; then
    local glue=$NDK/sources/android/native_app_glue
    mkdir -p "$S/native-app-glue/include" "$S/native-app-glue/lib" "$B/glue"
    "$LLVM/clang" --target=$(triple $abi)$API -fPIC -O2 -c "$glue/android_native_app_glue.c" -o "$B/glue/glue.o"
    "$LLVM/llvm-ar" rcs "$S/native-app-glue/lib/libnative_app_glue.a" "$B/glue/glue.o"
    cp "$glue/android_native_app_glue.h" "$S/native-app-glue/include/"
  fi
  build_freetype "$abi"
  build_xiph "$abi"
  build_sfml_deps "$abi"
  if [ ! -f "$S/sfml/lib/libsfml-graphics.so" ]; then
    # On Android, SFML installs into the NDK tree. Since 3.1 it builds static libraries unless asked.
    local ndk_sfml=$NDK/sources/third_party/sfml
    rm -rf "$ndk_sfml" "$B/sfml"
    cmk "$SRC/SFML-$SFML_VERSION" "$B/sfml" $(common $abi) -DSFML_USE_SYSTEM_DEPS=ON -DBUILD_SHARED_LIBS=ON -DSFML_BUILD_AUDIO=ON \
      -DSFML_BUILD_NETWORK=ON -DCMAKE_PREFIX_PATH="$D" -DCMAKE_FIND_ROOT_PATH="$D" \
      -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DFETCHCONTENT_SOURCE_DIR_SHEENBIDI="$SRC/SheenBidi-$SHEENBIDI_VERSION" \
      -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,max-page-size=16384"
    cmake --install "$B/sfml" --strip >/dev/null
    mkdir -p "$S/sfml/lib"
    cp -r "$ndk_sfml/include" "$S/sfml/"
    cp "$ndk_sfml/lib/$abi/"*.so "$ndk_sfml/lib/$abi/"*.a "$S/sfml/lib/"
    "$LLVM/llvm-strip" --strip-debug "$S/sfml/lib/libsfml-main.a"
    rm -rf "$ndk_sfml"
  fi
}

# SDL satellites, physics and scripting (built after SDL3 and freetype).
build_extras() { # abi
  local abi=$1 B=$WORK/build/$1 S=$WORK/stage/$1 D=$WORK/build/$1/deps
  local sdl_args="-DSDL3_DIR=$S/sdl3/lib/cmake/SDL3 -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,max-page-size=16384"
  if [ ! -f "$S/sdl3-image/lib/libSDL3_image.so" ]; then
    cmk "$SRC/SDL3_image-$SDL3_IMAGE_VERSION" "$B/sdl3-image" $(common $abi) $sdl_args -DBUILD_SHARED_LIBS=ON \
      -DSDLIMAGE_VENDORED=OFF -DSDLIMAGE_DEPS_SHARED=OFF -DSDLIMAGE_BACKEND_STB=ON -DSDLIMAGE_PNG_LIBPNG=OFF \
      -DSDLIMAGE_AVIF=OFF -DSDLIMAGE_JXL=OFF -DSDLIMAGE_TIF=OFF -DSDLIMAGE_WEBP=OFF -DSDLIMAGE_SVG=ON \
      -DSDLIMAGE_SAMPLES=OFF -DSDLIMAGE_TESTS=OFF -DCMAKE_INSTALL_PREFIX="$S/sdl3-image"
    cmake --install "$B/sdl3-image" --strip >/dev/null
  fi
  if [ ! -f "$S/sdl3-ttf/lib/libSDL3_ttf.so" ]; then
    cmk "$SRC/SDL3_ttf-$SDL3_TTF_VERSION" "$B/sdl3-ttf" $(common $abi) $sdl_args -DBUILD_SHARED_LIBS=ON \
      -DSDLTTF_VENDORED=OFF -DSDLTTF_HARFBUZZ=OFF -DSDLTTF_PLUTOSVG=OFF -DSDLTTF_SAMPLES=OFF \
      -DCMAKE_PREFIX_PATH="$D" -DCMAKE_FIND_ROOT_PATH="$D;$S/sdl3" -DCMAKE_INSTALL_PREFIX="$S/sdl3-ttf"
    cmake --install "$B/sdl3-ttf" --strip >/dev/null
  fi
  if [ ! -f "$S/sdl3-mixer/lib/libSDL3_mixer.so" ]; then
    cmk "$SRC/SDL3_mixer-$SDL3_MIXER_VERSION" "$B/sdl3-mixer" $(common $abi) $sdl_args -DBUILD_SHARED_LIBS=ON \
      -DSDLMIXER_VENDORED=OFF -DSDLMIXER_DEPS_SHARED=OFF -DSDLMIXER_TESTS=OFF -DSDLMIXER_EXAMPLES=OFF \
      -DSDLMIXER_FLAC_LIBFLAC=OFF -DSDLMIXER_GME=OFF -DSDLMIXER_MOD=OFF -DSDLMIXER_MP3_MPG123=OFF \
      -DSDLMIXER_MIDI_FLUIDSYNTH=OFF -DSDLMIXER_OPUS=OFF -DSDLMIXER_VORBIS_VORBISFILE=OFF \
      -DSDLMIXER_WAVPACK=OFF -DCMAKE_INSTALL_PREFIX="$S/sdl3-mixer"
    cmake --install "$B/sdl3-mixer" --strip >/dev/null
  fi
  if [ ! -f "$S/box2d/lib/libbox2d.a" ]; then
    # Box2D 3 picks NEON on arm64 and SSE2 on x86_64 itself; 32-bit ARM gets scalar math.
    cmk "$SRC/box2d-$BOX2D_VERSION" "$B/box2d" $(common $abi) -DBUILD_SHARED_LIBS=OFF -DBOX2D_SAMPLES=OFF \
      -DBOX2D_UNIT_TESTS=OFF -DBOX2D_BENCHMARKS=OFF -DBOX2D_DOCS=OFF -DBOX2D_VALIDATE=OFF -DBOX2D_PROFILE=OFF \
      -DCMAKE_INSTALL_PREFIX="$S/box2d"
    cmake --install "$B/box2d" >/dev/null
    "$LLVM/llvm-strip" --strip-debug "$S/box2d/lib/libbox2d.a"
  fi
  if [ ! -f "$S/box3d/lib/libbox3d.a" ]; then
    # Box3D's SIMD path targets SSE2/AVX2 and 64-bit NEON; 32-bit ARM uses scalar math.
    local no_simd=OFF; [ "$abi" = armeabi-v7a ] && no_simd=ON
    cmk "$SRC/box3d-$BOX3D_VERSION" "$B/box3d" $(common $abi) -DBUILD_SHARED_LIBS=OFF -DBOX3D_SAMPLES=OFF \
      -DBOX3D_UNIT_TESTS=OFF -DBOX3D_BENCHMARKS=OFF -DBOX3D_VALIDATE=OFF -DBOX3D_DISABLE_SIMD=$no_simd
    mkdir -p "$S/box3d/lib" "$S/box3d/include"
    cp "$(find "$B/box3d" -name libbox3d.a | head -1)" "$S/box3d/lib/"
    cp -r "$SRC/box3d-$BOX3D_VERSION/include/box3d" "$S/box3d/include/"
    "$LLVM/llvm-strip" --strip-debug "$S/box3d/lib/libbox3d.a"
  fi
  if [ ! -f "$S/lua/lib/liblua.a" ]; then
    local lua=$SRC/lua-$LUA_VERSION/src
    rm -rf "$B/lua"; mkdir -p "$B/lua" "$S/lua/include" "$S/lua/lib"
    for c in "$lua"/*.c; do
      case $(basename "$c") in lua.c|luac.c) continue ;; esac
      "$LLVM/clang" --target=$(triple $abi)$API -fPIC -O2 -DLUA_USE_POSIX -DLUA_USE_DLOPEN -c "$c" -o "$B/lua/$(basename "$c" .c).o"
    done
    "$LLVM/llvm-ar" rcs "$S/lua/lib/liblua.a" "$B/lua"/*.o
    cp "$lua"/lua.h "$lua"/luaconf.h "$lua"/lualib.h "$lua"/lauxlib.h "$lua"/lua.hpp "$S/lua/include/"
  fi
}

# SDL2 and its satellites. The IDE also hosts SDL3, whose Java glue uses the same package
# (org.libsdl.app), so SDL2's JNI names are moved to org.libsdl.sdl2 (see
# feature/runner/src/main/java/org/libsdl/sdl2/, which must match SDL2_VERSION).
build_sdl2() { # abi
  local abi=$1 B=$WORK/build/$1 S=$WORK/stage/$1 D=$WORK/build/$1/deps
  local sdl2=$SRC/SDL2-$SDL2_VERSION
  mkdir -p "$B" "$S"
  if ! grep -q org_libsdl_sdl2 "$sdl2/src/core/android/SDL_android.c"; then
    sed -i -e 's/org_libsdl_app/org_libsdl_sdl2/g' -e 's|org/libsdl/app/|org/libsdl/sdl2/|g' \
      "$sdl2/src/core/android/SDL_android.c" "$sdl2/src/hidapi/android/hid.cpp"
  fi
  if [ ! -f "$S/sdl2/lib/libSDL2.so" ]; then
    cmk "$sdl2" "$B/sdl2" $(common $abi) -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL2_DISABLE_SDL2MAIN=OFF \
      -DCMAKE_INSTALL_PREFIX="$S/sdl2" -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,max-page-size=16384"
    cmake --install "$B/sdl2" --strip >/dev/null
  fi
  local sdl_args="-DSDL2_DIR=$S/sdl2/lib/cmake/SDL2 -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,max-page-size=16384"
  if [ ! -f "$S/sdl2-image/lib/libSDL2_image.so" ]; then
    cmk "$SRC/SDL2_image-$SDL2_IMAGE_VERSION" "$B/sdl2-image" $(common $abi) $sdl_args -DBUILD_SHARED_LIBS=ON \
      -DSDL2IMAGE_VENDORED=OFF -DSDL2IMAGE_DEPS_SHARED=OFF -DSDL2IMAGE_BACKEND_STB=ON \
      -DSDL2IMAGE_AVIF=OFF -DSDL2IMAGE_JXL=OFF -DSDL2IMAGE_TIF=OFF -DSDL2IMAGE_WEBP=OFF -DSDL2IMAGE_SVG=ON \
      -DSDL2IMAGE_SAMPLES=OFF -DSDL2IMAGE_TESTS=OFF -DCMAKE_INSTALL_PREFIX="$S/sdl2-image"
    cmake --install "$B/sdl2-image" --strip >/dev/null
  fi
  build_freetype "$abi"
  if [ ! -f "$S/sdl2-ttf/lib/libSDL2_ttf.so" ]; then
    cmk "$SRC/SDL2_ttf-$SDL2_TTF_VERSION" "$B/sdl2-ttf" $(common $abi) $sdl_args -DBUILD_SHARED_LIBS=ON \
      -DSDL2TTF_VENDORED=OFF -DSDL2TTF_HARFBUZZ=OFF -DSDL2TTF_SAMPLES=OFF \
      -DCMAKE_PREFIX_PATH="$D" -DCMAKE_FIND_ROOT_PATH="$D;$S/sdl2" -DCMAKE_INSTALL_PREFIX="$S/sdl2-ttf"
    cmake --install "$B/sdl2-ttf" --strip >/dev/null
  fi
  if [ ! -f "$S/sdl2-mixer/lib/libSDL2_mixer.so" ]; then
    cmk "$SRC/SDL2_mixer-$SDL2_MIXER_VERSION" "$B/sdl2-mixer" $(common $abi) $sdl_args -DBUILD_SHARED_LIBS=ON \
      -DSDL2MIXER_VENDORED=OFF -DSDL2MIXER_DEPS_SHARED=OFF -DSDL2MIXER_SAMPLES=OFF \
      -DSDL2MIXER_FLAC_LIBFLAC=OFF -DSDL2MIXER_GME=OFF -DSDL2MIXER_MOD=OFF -DSDL2MIXER_MP3_MPG123=OFF \
      -DSDL2MIXER_MIDI_FLUIDSYNTH=OFF -DSDL2MIXER_OPUS=OFF -DSDL2MIXER_VORBIS=STB \
      -DSDL2MIXER_WAVPACK=OFF -DCMAKE_INSTALL_PREFIX="$S/sdl2-mixer"
    cmake --install "$B/sdl2-mixer" --strip >/dev/null
  fi
}

# Dear ImGui as a static library: the core, imgui_stdlib and the backends that work on
# Android (SDL2, SDL3, SDL renderers, OpenGL ES 3, Vulkan, android_native_app_glue).
build_imgui() { # abi
  local abi=$1 B=$WORK/build/$1/imgui S=$WORK/stage/$1/imgui I=$SRC/imgui-$IMGUI_VERSION
  [ -f "$S/lib/libimgui.a" ] && return
  local sdl3=${SDL3_STAGE:-$WORK/stage/$1/sdl3} sdl2=$WORK/stage/$1/sdl2
  rm -rf "$B" "$S"; mkdir -p "$B" "$S/include" "$S/lib"
  local flags="--target=$(triple $abi)$API -fPIC -O2 -std=c++17 -DIMGUI_IMPL_OPENGL_ES3 -I$I -I$I/backends"
  for c in "$I"/imgui*.cpp "$I/misc/cpp/imgui_stdlib.cpp" \
           "$I"/backends/imgui_impl_{sdl3,sdlrenderer3,opengl3,vulkan,android}.cpp; do
    local inc=""
    case $c in *sdl3*|*sdlrenderer3*) inc="-I$sdl3/include" ;; esac
    "$LLVM/clang++" $flags $inc -c "$c" -o "$B/$(basename "$c" .cpp).o"
  done
  for c in "$I"/backends/imgui_impl_{sdl2,sdlrenderer2}.cpp; do
    "$LLVM/clang++" $flags -I"$sdl2/include/SDL2" -c "$c" -o "$B/$(basename "$c" .cpp).o"
  done
  "$LLVM/llvm-ar" rcs "$S/lib/libimgui.a" "$B"/*.o
  "$LLVM/llvm-strip" --strip-debug "$S/lib/libimgui.a"
  cp "$I"/imgui.h "$I"/imconfig.h "$I"/imgui_internal.h "$I"/imstb_*.h "$I/misc/cpp/imgui_stdlib.h" "$S/include/"
  cp "$I"/backends/imgui_impl_{sdl2,sdl3,sdlrenderer2,sdlrenderer3,opengl3,opengl3_loader,vulkan,android}.h "$S/include/"
}

# LVGL as a static library: the core, its SDL2 display/input driver, the widgets demo and
# lv_nativeforge (packages/lvgl/), configured by packages/lvgl/lv_conf.h, which is installed
# with the headers so programs see the same settings. Compiled through a generated
# build.ninja (about 500 files per ABI).
build_lvgl() { # abi sdl2-include-dir
  local abi=$1 sdl2_include=$2 B=$WORK/build/$1/lvgl S=$WORK/stage/$1/lvgl L=$SRC/lvgl-$LVGL_VERSION
  local P=$REPO/packages/lvgl
  [ -f "$S/lib/liblvgl.a" ] && return
  rm -rf "$B" "$S"; mkdir -p "$B" "$S/include/lvgl/include" "$S/lib"
  {
    echo "rule cc"
    echo "  command = $LLVM/clang --target=$(triple $abi)$API -fPIC -O2 -ffunction-sections -fdata-sections" \
      "-I$P -I$L -I$sdl2_include -DLV_LVGL_H_INCLUDE_SIMPLE -include $P/android_compat.h -c \$in -o \$out"
    (cd "$L" && find src demos/widgets -name '*.c' && echo demos/lv_demos.c) | LC_ALL=C sort | while read -r c; do
      echo "build obj/${c%.c}.o: cc $L/$c"
    done
    echo "build obj/lv_nativeforge.o: cc $P/lv_nativeforge.c"
    echo "build obj/lv_nativeforge_font.o: cc $P/lv_nativeforge_font.c"
    echo "build obj/lv_nativeforge_ttf.o: cc $B/lv_nativeforge_ttf.c"
  } > "$B/build.ninja"
  # Montserrat-Medium.ttf from LVGL's sources (the font of its built-in bitmap fonts) as a C
  # array, for lv_nativeforge_font() sizes above the largest built-in one.
  python3 - "$L/scripts/generators/built_in_font/Montserrat-Medium.ttf" "$B/lv_nativeforge_ttf.c" <<'PY'
import sys
data = open(sys.argv[1], "rb").read()
with open(sys.argv[2], "w") as out:
    out.write("/* Montserrat-Medium.ttf (SIL OFL 1.1), generated by packages/build-android-libs.sh */\n")
    out.write("const unsigned char lv_nativeforge_montserrat_ttf[] = {\n")
    for i in range(0, len(data), 16):
        out.write("".join(f"{b}," for b in data[i:i + 16]) + "\n")
    out.write("};\n")
    out.write(f"const unsigned int lv_nativeforge_montserrat_ttf_len = {len(data)};\n")
PY
  ninja -C "$B" -j"$JOBS" >"$B.log" 2>&1 || { grep -m5 -A8 "FAILED:" "$B.log"; exit 1; }
  (cd "$B" && find obj -name '*.o' | LC_ALL=C sort | xargs "$LLVM/llvm-ar" rcsD "$S/lib/liblvgl.a")
  "$LLVM/llvm-strip" --strip-debug "$S/lib/liblvgl.a"
  # Headers in LVGL's own layout under include/lvgl/, so both "lvgl.h" and "lvgl/lvgl.h"
  # (and "lvgl/demos/lv_demos.h") work as in LVGL's desktop simulator projects.
  cp -r "$L/include/lvgl" "$S/include/lvgl/include/"
  cp "$L/lvgl.h" "$S/include/lvgl/"
  (cd "$L" && find demos -name '*.h' | while read -r h; do mkdir -p "$S/include/lvgl/$(dirname "$h")"; cp "$h" "$S/include/lvgl/$h"; done)
  printf '#include "lvgl/lvgl.h"\n' > "$S/include/lvgl.h"
  cp "$P/lv_conf.h" "$P/lv_nativeforge.h" "$S/include/"
  mkdir -p "$S/share/licenses/lvgl"
  cp "$L/LICENCE.txt" "$S/share/licenses/lvgl/LICENCE.txt"
  cp "$L/COPYRIGHTS.md" "$S/share/licenses/lvgl/COPYRIGHTS.md"
  cp "$L/scripts/generators/built_in_font/font_license/Montserrat/OFL.txt" "$S/share/licenses/lvgl/Montserrat-OFL.txt"
  cp "$REPO/LICENSE.runtime" "$S/share/licenses/lvgl/lv_nativeforge-LICENSE"
}

# Allegro 5 on its SDL2 backend (OpenGL ES 2), one shared library per add-on like a desktop
# install: primitives, font, ttf, image (BMP, PCX, TGA, DDS, PNG, JPEG), audio (through SDL),
# acodec (WAV, VOC, Ogg Vorbis, FLAC, MP3), color, memfile and main. FreeType, libpng,
# libjpeg-turbo, Ogg, Vorbis and FLAC are linked in statically; zlib is Android's own.
build_allegro() { # abi sdl2-prefix (include/SDL2 and lib/libSDL2.so)
  local abi=$1 sdl2=$2 B=$WORK/build/$1 S=$WORK/stage/$1/allegro D=$WORK/build/$1/deps
  [ -f "$S/lib/liballegro_acodec.so" ] && return
  mkdir -p "$B"
  build_freetype "$abi"
  build_xiph "$abi"
  if [ ! -f "$D/lib/libpng16.a" ]; then
    cmk "$SRC/libpng-$LIBPNG_VERSION" "$B/libpng" $(common $abi) -DPNG_SHARED=OFF -DPNG_STATIC=ON \
      -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DPNG_FRAMEWORK=OFF -DCMAKE_INSTALL_PREFIX="$D"
    cmake --install "$B/libpng" >/dev/null
  fi
  if [ ! -f "$D/lib/libjpeg.a" ]; then
    # The x86_64 SIMD code needs nasm; leave it out so every build machine gives the same library.
    local simd=ON; [ "$abi" = x86_64 ] && simd=OFF
    cmk "$SRC/libjpeg-turbo-$LIBJPEG_TURBO_VERSION" "$B/libjpeg" $(common $abi) -DENABLE_SHARED=OFF \
      -DENABLE_STATIC=ON -DWITH_TURBOJPEG=OFF -DWITH_TOOLS=OFF -DWITH_TESTS=OFF -DWITH_SIMD=$simd \
      -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_INSTALL_PREFIX="$D"
    cmake --install "$B/libjpeg" >/dev/null
  fi
  rm -rf "$B/allegro" "$S"
  cmk "$SRC/allegro5-$ALLEGRO_VERSION" "$B/allegro" $(common $abi) -DALLEGRO_SDL=ON -DSHARED=ON \
    -DSDL2_INCLUDE_DIR="$sdl2/include/SDL2" -DSDL2_LIBRARY="$sdl2/lib/libSDL2.so" \
    -DWANT_DOCS=OFF -DWANT_EXAMPLES=OFF -DWANT_DEMO=OFF -DWANT_TESTS=OFF -DWANT_RELEASE_LOGGING=OFF \
    -DWANT_NATIVE_DIALOG=OFF -DWANT_VIDEO=OFF -DWANT_PHYSFS=OFF -DWANT_NATIVE_IMAGE_LOADER=OFF \
    -DWANT_IMAGE_WEBP=OFF -DWANT_IMAGE_FREEIMAGE=OFF -DWANT_OPENAL=OFF -DWANT_OPENSL=OFF -DWANT_ALSA=OFF \
    -DWANT_OSS=OFF -DWANT_PULSEAUDIO=OFF -DWANT_OPUS=OFF -DWANT_DUMB=OFF -DWANT_OPENMPT=OFF \
    -DPREFER_STATIC_DEPS=ON -DFLAC_STATIC=ON \
    -DMINIMP3_INCLUDE_DIRS="$SRC/SDL2_mixer-$SDL2_MIXER_VERSION/src/codecs/minimp3" \
    -DCMAKE_PREFIX_PATH="$D" -DCMAKE_FIND_ROOT_PATH="$D" -DCMAKE_INSTALL_PREFIX="$S" \
    -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-z,max-page-size=16384"
  cmake --install "$B/allegro" --strip >/dev/null
  find "$S" -path '*/lib/pkgconfig/*.pc' | while read -r pc; do sed -i 's|^prefix=.*|prefix=${pcfiledir}/../..|' "$pc"; done
  # find_package(Allegro) on the phone: the static libraries are already inside the add-ons, and
  # system libraries are named, not given as paths on the build machine.
  python3 - "$S/lib/cmake/allegro" <<'PY2'
import pathlib, re, sys
d = pathlib.Path(sys.argv[1])
def link_list(m):
    keep = []
    for item in m.group(2).split(";"):
        if item.endswith(".a"):
            continue
        so = re.fullmatch(r"/.*/lib([^/]+)\.so", item)
        keep.append(so.group(1) if so else item)
    return m.group(1) + ";".join(keep) + '"'
targets = d / "AllegroTargets.cmake"
text = re.sub(r'(INTERFACE_LINK_LIBRARIES ")([^"]*)"', link_list, targets.read_text())
# Allegro 5.2.11 also exports its source folder as an include folder of one target.
text = re.sub(r'(INTERFACE_INCLUDE_DIRECTORIES ")([^"]*)"',
              lambda m: m.group(1) + ";".join(i for i in m.group(2).split(";") if not i.startswith("/")) + '"', text)
targets.write_text(text)
config = d / "AllegroConfig.cmake"
config.write_text(re.sub(r'set\(ALLEGRO_PKG_HOST_SYSTEM "[^"]*"\)', 'set(ALLEGRO_PKG_HOST_SYSTEM "Linux")', config.read_text()))
PY2
  ! grep -rq "$WORK\|$NDK" "$S/lib/cmake" || { echo "Build paths left in Allegro's CMake files" >&2; exit 1; }
  local lic=$S/share/licenses/allegro
  mkdir -p "$lic"
  cp "$SRC/allegro5-$ALLEGRO_VERSION/LICENSE.txt" "$lic/LICENSE.txt"
  cp "$SRC/freetype-$FREETYPE_VERSION/docs/FTL.TXT" "$lic/freetype-FTL.TXT"
  cp "$SRC/libpng-$LIBPNG_VERSION/LICENSE" "$lic/libpng-LICENSE"
  cp "$SRC/libjpeg-turbo-$LIBJPEG_TURBO_VERSION/LICENSE.md" "$lic/libjpeg-turbo-LICENSE.md"
  cp "$SRC/libjpeg-turbo-$LIBJPEG_TURBO_VERSION/README.ijg" "$lic/libjpeg-turbo-README.ijg"
  cp "$SRC/libogg-$OGG_VERSION/COPYING" "$lic/libogg-COPYING"
  cp "$SRC/libvorbis-$VORBIS_VERSION/COPYING" "$lic/libvorbis-COPYING"
  cp "$SRC/flac-$FLAC_VERSION/COPYING.Xiph" "$lic/flac-COPYING.Xiph"
  cp "$SRC/SDL2_mixer-$SDL2_MIXER_VERSION/src/codecs/minimp3/LICENSE" "$lic/minimp3-LICENSE"
}

rust_target() {
  case $1 in
    arm64-v8a) echo aarch64-linux-android ;; armeabi-v7a) echo armv7-linux-androideabi ;;
    x86_64) echo x86_64-linux-android ;; x86) echo i686-linux-android ;;
  esac
}

# Slint's C++ API with the software renderer and no windowing backend: programs draw through
# slint_nativeforge.h (packages/slint/) on SDL3. Two Rust builds per ABI: libslint_cpp.so, and
# slint-compiler, which turns .slint files into C++ headers on the phone (built for size).
build_slint() { # abi
  local abi=$1 L=$SRC/slint-$SLINT_VERSION S=$WORK/stage/$1/slint B=$WORK/build/$1/slint P=$REPO/packages/slint
  [ -f "$S/lib/libslint_cpp.so" ] && [ -x "$S/bin/slint-compiler" ] && return
  rm -rf "$S" "$B.log"; mkdir -p "$S/include/slint" "$S/lib/cmake/Slint" "$S/bin" "$S/share/licenses/slint" "$B"
  local rt cc var
  rt=$(rust_target "$abi"); cc=$LLVM/$(triple "$abi")$API-clang; var=${rt//-/_}
  # No build paths or build ids in the binaries, so rebuilds give the same bytes.
  local flags="--remap-path-prefix=$L=/slint --remap-path-prefix=${CARGO_HOME:-$HOME/.cargo}=/cargo"
  flags="$flags -C link-arg=-Wl,-z,max-page-size=16384 -C link-arg=-Wl,--build-id=none"
  slint_cargo() { # opt-level rustflags cargo-args...
    local opt=$1 rustflags=$2; shift 2
    env "CARGO_TARGET_${var^^}_LINKER=$cc" "CC_$var=$cc" "CXX_$var=$cc++" "AR_$var=$LLVM/llvm-ar" \
      CARGO_TARGET_DIR="$B/target" CARGO_PROFILE_RELEASE_OPT_LEVEL="$opt" CARGO_PROFILE_RELEASE_LTO=true \
      CARGO_PROFILE_RELEASE_CODEGEN_UNITS=1 CARGO_PROFILE_RELEASE_STRIP=true CARGO_PROFILE_RELEASE_PANIC=abort \
      RUSTFLAGS="$rustflags" SLINT_GENERATED_INCLUDE_DIR="$B/include" SOURCE_DATE_EPOCH=0 \
      cargo +"$RUST_VERSION" build --offline --release --manifest-path "$L/Cargo.toml" --target "$rt" "$@" \
      >>"$B.log" 2>&1 || { tail -30 "$B.log"; exit 1; }
  }
  slint_cargo 3 "$flags -C link-arg=-Wl,-soname,libslint_cpp.so" -p slint-cpp --no-default-features --features std,renderer-software
  slint_cargo z "$flags" -p slint-compiler --no-default-features --features cpp
  cp "$B/target/$rt/release/libslint_cpp.so" "$S/lib/"
  cp "$B/target/$rt/release/slint-compiler" "$S/bin/"
  # Headers in Slint's installed layout (include/slint/), minus the APIs of features not built.
  cp -r "$L/api/cpp/include/." "$B/include/." "$S/include/slint/"
  rm -f "$S/include/slint/"{slint-interpreter.h,slint_interpreter.h,slint-stm32.h,slint-testing.h}
  cp "$P/slint_nativeforge.h" "$S/include/slint/"
  cp "$P/SlintConfig.cmake" "$L/api/cpp/cmake/SlintMacro.cmake" "$S/lib/cmake/Slint/"
  cat > "$S/lib/cmake/Slint/SlintConfigVersion.cmake" <<EOF
set(PACKAGE_VERSION "$SLINT_VERSION")
if(PACKAGE_FIND_VERSION VERSION_GREATER PACKAGE_VERSION OR NOT PACKAGE_FIND_VERSION_MAJOR EQUAL ${SLINT_VERSION%%.*})
  set(PACKAGE_VERSION_COMPATIBLE FALSE)
else()
  set(PACKAGE_VERSION_COMPATIBLE TRUE)
  if(PACKAGE_FIND_VERSION STREQUAL PACKAGE_VERSION)
    set(PACKAGE_VERSION_EXACT TRUE)
  endif()
endif()
EOF
  local lic=$S/share/licenses/slint
  cp "$L/LICENSE.md" "$lic/LICENSE.md"
  cp "$L/LICENSES/GPL-3.0-only.txt" "$L/LICENSES/LicenseRef-Slint-Royalty-free-2.0.md" \
    "$L/LICENSES/LicenseRef-Slint-Software-3.0.md" "$L/LICENSES/OFL-1.1.txt" "$L/LICENSES/MIT.txt" \
    "$L/LICENSES/Apache-2.0.txt" "$L/LICENSES/BSD-3-Clause.txt" "$L/LICENSES/ISC.txt" "$L/LICENSES/Unlicense.txt" "$lic/"
  cp "$REPO/LICENSE.runtime" "$lic/slint_nativeforge-LICENSE"
  # The Rust crates linked into the library and the compiler, with their licenses (Inter, the
  # fallback font inside the library, is under OFL-1.1).
  for crate in "slint-cpp --no-default-features --features std,renderer-software" "slint-compiler --no-default-features --features cpp"; do
    # shellcheck disable=SC2086
    cargo +"$RUST_VERSION" tree --offline --manifest-path "$L/Cargo.toml" --target "$rt" -e normal \
      --prefix none --format "{p} ({l})" -p $crate 2>/dev/null
  done | sed 's| (/slint[^)]*)||; s| (\*)$||' | sed "s|($L[^)]*) ||" | LC_ALL=C sort -u > "$lic/CRATES.txt"
}

# tic and infocmp for the build machine, from the same ncurses sources: they turn
# misc/terminfo.src into the compiled-in terminal descriptions below, so the result does not
# depend on the build machine's own ncurses.
build_ncurses_host() {
  local H=$WORK/build/ncurses-host N=$SRC/ncurses-${NCURSES_VERSION/+/-}
  [ -x "$H/progs/tic" ] && [ -x "$H/progs/infocmp" ] && return
  rm -rf "$H"; mkdir -p "$H"
  (cd "$H" && CC=gcc "$N/configure" --without-shared --without-cxx --without-cxx-binding --without-ada \
      --without-tests --without-manpages --enable-widec >configure.log 2>&1 &&
    make -j"$JOBS" -C include >make.log 2>&1 && make -j"$JOBS" -C ncurses >>make.log 2>&1 &&
    make -j"$JOBS" -C progs tic infocmp >>make.log 2>&1) || { tail -20 "$H"/*.log; exit 1; }
}

# ncurses with wide characters (ncursesw, panelw, menuw, formw) as static libraries. There
# is no terminfo database: the descriptions of the terminals NativeForge's console reports
# (TERM=xterm-256color) are compiled in, so text UIs work the same when run from the IDE and
# in exported apps, which have no terminfo files. The package is named "ncursesw" because
# Termux's "ncurses" (the shared library bash, nano and less need) must keep its name: the
# bundled index comes first, and a package of the same name would replace Termux's.
build_ncurses() { # abi
  local abi=$1 B=$WORK/build/$1/ncurses S=$WORK/stage/$1/ncursesw N=$SRC/ncurses-${NCURSES_VERSION/+/-}
  local H=$WORK/build/ncurses-host
  [ -f "$S/lib/libncursesw.a" ] && return
  build_ncurses_host
  rm -rf "$B" "$S"; mkdir -p "$B" "$S/share/licenses/ncursesw"
  (cd "$B" && CC="$LLVM/clang --target=$(triple $abi)$API" CFLAGS="-O2 -fPIC -ffunction-sections -fdata-sections" \
      AR="$LLVM/llvm-ar" RANLIB="$LLVM/llvm-ranlib" STRIP="$LLVM/llvm-strip" \
      "$N/configure" --host="$(triple $abi)" --build=x86_64-pc-linux-gnu --prefix=/ \
      --without-shared --with-normal --without-debug --without-cxx --without-cxx-binding --without-ada \
      --without-progs --without-tests --without-manpages --enable-widec --enable-overwrite \
      --disable-database --disable-db-install --disable-home-terminfo \
      --with-fallbacks=xterm-256color,xterm,vt100,linux,dumb \
      --with-tic-path="$H/progs/tic" --with-infocmp-path="$H/progs/infocmp" >configure.log 2>&1 &&
    make -j"$JOBS" libs >make.log 2>&1 && make install.libs install.includes DESTDIR="$S" >>make.log 2>&1) ||
    { tail -30 "$B"/*.log; exit 1; }
  # Plain files instead of the ncurses.h -> curses.h symbolic link.
  find "$S" -type l | while read -r l; do cp --remove-destination "$(readlink -f "$l")" "$l"; done
  rm -rf "$S/bin" "$S/lib/pkgconfig" "$S/share/terminfo" "$S/share/tabset"
  "$LLVM/llvm-strip" --strip-debug "$S"/lib/*.a
  cp "$N/COPYING" "$S/share/licenses/ncursesw/COPYING"
}

# SQLite's single-file amalgamation (sqlite3.c, sqlite3.h, sqlite3ext.h), generated once from the
# canonical sources with the host C compiler. The generator scripts run in jimsh, which SQLite's
# configure builds from its own sources, so no Tcl installation is needed.
amalgamate_sqlite() {
  local A=$WORK/build/sqlite-amalgamation
  [ -f "$A/sqlite3.c" ] && return
  rm -rf "$A"; mkdir -p "$A"
  (cd "$A" && "$SRC/sqlite3-$SQLITE_VERSION/configure" --disable-tcl >configure.log 2>&1 &&
    make sqlite3.c >make.log 2>&1) || { tail -20 "$A"/*.log; exit 1; }
}

# SQLite as a static library: full-text search (FTS5), R*Tree, math functions and JSON.
# Temporary tables and indexes stay in memory (Android has no /tmp); PRAGMA temp_store
# can still move them to files under $TMPDIR.
build_sqlite() { # abi
  local abi=$1 B=$WORK/build/$1/sqlite S=$WORK/stage/$1/sqlite3 A=$WORK/build/sqlite-amalgamation
  [ -f "$S/lib/libsqlite3.a" ] && return
  amalgamate_sqlite
  rm -rf "$B" "$S"; mkdir -p "$B" "$S/include" "$S/lib" "$S/share/licenses/sqlite3"
  "$LLVM/clang" --target=$(triple $abi)$API -fPIC -O2 -DSQLITE_THREADSAFE=1 -DSQLITE_TEMP_STORE=2 \
    -DSQLITE_ENABLE_FTS5 -DSQLITE_ENABLE_RTREE -DSQLITE_ENABLE_MATH_FUNCTIONS -DSQLITE_ENABLE_COLUMN_METADATA \
    -DHAVE_USLEEP=1 -DHAVE_LOCALTIME_R=1 -DHAVE_GMTIME_R=1 -c "$A/sqlite3.c" -o "$B/sqlite3.o"
  "$LLVM/llvm-ar" rcs "$S/lib/libsqlite3.a" "$B/sqlite3.o"
  "$LLVM/llvm-strip" --strip-debug "$S/lib/libsqlite3.a"
  cp "$A/sqlite3.h" "$A/sqlite3ext.h" "$S/include/"
  cp "$SRC/sqlite3-$SQLITE_VERSION/LICENSE.md" "$S/share/licenses/sqlite3/LICENSE.md"
}

# flecs as a static library: the C core with every default addon (systems, pipelines, prefabs,
# timers, reflection, JSON, scripts, the REST explorer...) and its header-only C++ API.
# Built optimised; asserts stay on, so mistakes in user code stop with a message instead of
# corrupting the world.
build_flecs() { # abi
  local abi=$1 B=$WORK/build/$1/flecs S=$WORK/stage/$1/flecs H=$SRC/headers
  [ -f "$S/lib/libflecs.a" ] && return
  rm -rf "$B" "$S"; mkdir -p "$B" "$S/include" "$S/lib" "$S/share/licenses/flecs"
  cp "$H/flecs-flecs.h" "$S/include/flecs.h"
  "$LLVM/clang" --target=$(triple $abi)$API -fPIC -O2 -I"$S/include" -c "$H/flecs-flecs.c" -o "$B/flecs.o"
  "$LLVM/llvm-ar" rcs "$S/lib/libflecs.a" "$B/flecs.o"
  "$LLVM/llvm-strip" --strip-debug "$S/lib/libflecs.a"
  cp "$H/flecs-LICENSE" "$S/share/licenses/flecs/LICENSE"
}

# Mbed TLS: TLS 1.2 and 1.3, certificates and cryptography, static.
build_mbedtls() { # abi
  local abi=$1 B=$WORK/build/$1/mbedtls-package S=$WORK/stage/$1/mbedtls
  [ -f "$S/lib/libmbedtls.a" ] && return
  rm -rf "$B" "$S"; mkdir -p "${B%/*}" "$S/share/licenses/mbedtls"
  # Its messages name source files: without the build's own paths, every machine makes the same archive.
  cmk "$SRC/mbedtls-package" "$B" $(common $abi) -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DGEN_FILES=OFF \
    -DMBEDTLS_FATAL_WARNINGS=OFF -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DUSE_STATIC_MBEDTLS_LIBRARY=ON \
    -DCMAKE_C_FLAGS="-ffile-prefix-map=$SRC/mbedtls-package=mbedtls" -DCMAKE_INSTALL_PREFIX="$S"
  cmake --install "$B" >/dev/null
  "$LLVM/llvm-strip" --strip-debug "$S"/lib/*.a
  cp "$SRC/mbedtls-package/LICENSE" "$S/share/licenses/mbedtls/LICENSE"
}

# whisper.cpp: speech to text on the processor of the phone, in one static library. On arm64 it has its kernels twice:
# for every phone, and for those with half precision and dot products (2018 and later), which are several times faster.
# packages/whisper/nf_kernels.c chooses when the program runs.
build_whisper() { # abi
  local abi=$1 B=$WORK/build/$1/whisper S=$WORK/stage/$1/whisper C=$SRC/whisper-$WHISPER_VERSION P=$REPO/packages/whisper
  [ -f "$S/lib/libwhisper.a" ] && return
  rm -rf "$B" "$B-fast" "$S"; mkdir -p "$B" "$S/lib/cmake/whisper" "$S/include" "$S/share/licenses/whisper"
  # Asserts name source files: without the build's own paths, every machine makes the same archive.
  local flags="-ffile-prefix-map=$C=whisper" llamafile=ON
  # Its kernels need half precision, which not every armeabi-v7a phone has.
  [ "$abi" = armeabi-v7a ] && llamafile=OFF
  kernels() { # build folder, extra options...
    local bld=$1; shift
    cmk "$C" "$bld" $(common $abi) -DBUILD_SHARED_LIBS=OFF -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_EXAMPLES=OFF \
      -DWHISPER_BUILD_SERVER=OFF -DGGML_NATIVE=OFF -DGGML_OPENMP=OFF -DGGML_CCACHE=OFF -DGGML_LLAMAFILE=$llamafile \
      -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" "$@"
  }
  kernels "$B"
  local script=$B/merge.mri lib
  { echo "create $B/libwhisper.a"
    for lib in whisper ggml ggml-base; do echo "addlib $(find "$B" -name "lib$lib.a" | head -1)"; done; } > "$script"
  if [ "$abi" = arm64-v8a ]; then
    kernels "$B-fast" -DGGML_CPU_ARM_ARCH=armv8.2-a+dotprod+fp16
    # Every symbol of each copy gets a name of its own, also those of inline functions: nothing compiled for newer
    # phones may stand in for its like on the others.
    local kind bld
    for kind in base fast; do
      bld=$B; [ $kind = fast ] && bld=$B-fast
      cp "$(find "$bld" -name libggml-cpu.a | head -1)" "$B/$kind.a"
      "$LLVM/llvm-nm" --defined-only --extern-only --format=just-symbols "$B/$kind.a" | grep -v ':$' | sed '/^$/d' | sort -u |
        awk -v k=$kind '{ print $1, "nf_" k "_" $1 }' > "$B/$kind.names"
      "$LLVM/llvm-objcopy" --redefine-syms="$B/$kind.names" "$B/$kind.a"
      echo "addlib $B/$kind.a" >> "$script"
    done
    (cd "$P" && "$LLVM/clang" --target=$(triple $abi)$API -std=c17 -O2 -fPIC -Wall -Wextra -Werror -c nf_kernels.c -o "$B/nf_kernels.o")
    echo "addmod $B/nf_kernels.o" >> "$script"
  else
    echo "addlib $(find "$B" -name libggml-cpu.a | head -1)" >> "$script"
  fi
  printf 'save\nend\n' >> "$script"
  "$LLVM/llvm-ar" -M < "$script"
  "$LLVM/llvm-strip" --strip-debug "$B/libwhisper.a"
  cp "$B/libwhisper.a" "$S/lib/"
  cp "$C/include/whisper.h" "$C"/ggml/include/{ggml,ggml-alloc,ggml-backend,ggml-cpu}.h "$S/include/"
  cp "$P/whisper-config.cmake" "$S/lib/cmake/whisper/"
  cp "$C/LICENSE" "$S/share/licenses/whisper/LICENSE"
  # Its matrix multiplication comes from llamafile.
  sed -n '1,/^$/s|^// \{0,1\}||p' "$C/ggml/src/ggml-cpu/llamafile/sgemm.cpp" > "$S/share/licenses/whisper/llamafile-LICENSE"
}

# libnfandroid.so, from this repository: no download. Its Java side is in feature/runner.
build_android_bridge() { # abi
  local abi=$1 S=$WORK/stage/$1/android-bridge P=$REPO/packages/android-bridge
  rm -rf "$S"; mkdir -p "$S/lib/cmake/android-bridge" "$S/share/licenses/android-bridge"
  cp -r "$P/include" "$S/include"
  # Compiled from its own folder and without a build ID, so every machine makes the same file.
  (cd "$P" && "$LLVM/clang" --target=$(triple $abi)$API -std=c17 -O2 -fPIC -fvisibility=hidden -Wall -Wextra -Werror -Iinclude \
    -shared -Wl,-soname,libnfandroid.so -Wl,--no-undefined -Wl,--build-id=none -Wl,-z,max-page-size=16384 -s \
    nf_android.c -llog -o "$S/lib/libnfandroid.so")
  cp "$P/android-bridgeConfig.cmake" "$S/lib/cmake/android-bridge/"
  cp "$REPO/LICENSE.runtime" "$S/share/licenses/android-bridge/LICENSE"
}

# Vulkan headers and the NDK's libvulkan.so link stub (the library itself is part of Android).
stage_vulkan() { # abi
  local S=$WORK/stage/$1/vulkan sys=$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr
  rm -rf "$S"; mkdir -p "$S/include" "$S/lib"
  cp -r "$sys/include/vulkan" "$sys/include/vk_video" "$S/include/"
  cp "$sys/lib/$(triple $1 | sed 's/armv7a/arm/')/$API/libvulkan.so" "$S/lib/"
}

licenses_new() { # abi
  local S=$WORK/stage/$1
  lic() { mkdir -p "$S/$1/share/licenses/$1"; cp "$2" "$S/$1/share/licenses/$1/$3"; }
  lic sdl2 "$SRC/SDL2-$SDL2_VERSION/LICENSE.txt" LICENSE.txt
  lic sdl2-image "$SRC/SDL2_image-$SDL2_IMAGE_VERSION/LICENSE.txt" LICENSE.txt
  lic sdl2-ttf "$SRC/SDL2_ttf-$SDL2_TTF_VERSION/LICENSE.txt" LICENSE.txt
  lic sdl2-ttf "$SRC/freetype-$FREETYPE_VERSION/docs/FTL.TXT" freetype-FTL.TXT
  lic sdl2-mixer "$SRC/SDL2_mixer-$SDL2_MIXER_VERSION/LICENSE.txt" LICENSE.txt
  lic imgui "$SRC/imgui-$IMGUI_VERSION/LICENSE.txt" LICENSE.txt
  lic vulkan "$NDK/NOTICE" NDK-NOTICE
}

# Header-only packages, the same for every ABI (architecture "all").
stage_headers() {
  local S=$WORK/stage/all H=$SRC/headers
  rm -rf "$S"; mkdir -p "$S"
  hdr() { mkdir -p "$S/$1/include" "$S/$1/lib" "$S/$1/share/licenses/$1"; }
  hdr glm; cp -r "$SRC/glm-$GLM_VERSION/glm" "$S/glm/include/"; find "$S/glm/include" -name 'CMakeLists.txt' -delete
  cp "$SRC/glm-$GLM_VERSION/copying.txt" "$S/glm/share/licenses/glm/copying.txt"
  hdr nlohmann-json; cp -r "$SRC/json-$JSON_VERSION/single_include/nlohmann" "$S/nlohmann-json/include/"
  cp "$SRC/json-$JSON_VERSION/LICENSE.MIT" "$S/nlohmann-json/share/licenses/nlohmann-json/"
  hdr raygui; cp "$H/raygui.h" "$S/raygui/include/"; cp "$H/raygui-LICENSE" "$S/raygui/share/licenses/raygui/LICENSE"
  hdr entt; mkdir -p "$S/entt/include/entt"; cp "$H/entt.hpp" "$S/entt/include/entt/"; cp "$H/entt-LICENSE" "$S/entt/share/licenses/entt/LICENSE"
  hdr miniaudio; cp "$H/miniaudio.h" "$S/miniaudio/include/"; cp "$H/miniaudio-LICENSE" "$S/miniaudio/share/licenses/miniaudio/LICENSE"
  hdr stb; for f in "$H"/stb-stb_*; do cp "$f" "$S/stb/include/$(basename "$f" | sed 's/^stb-//')"; done
  cp "$H/stb-LICENSE" "$S/stb/share/licenses/stb/LICENSE"
}

# Architecture-independent packages that need no NDK: Meson and Cython hold each tool's runnable
# source tree, python-wasi is CPython built for WebAssembly.
PYTHON_TOOLS="meson cython python-wasi"
only_python_tools() { # true for ONLY runs that build nothing but these packages
  [ -n "$ONLY" ] || return 1
  local n; for n in $ONLY; do [[ " $PYTHON_TOOLS " == *" $n "* ]] || return 1; done
}

fetch_python_tools() {
  if wanted meson; then fetch "$PYPI/m/meson/meson-$MESON_VERSION.tar.gz" "meson-$MESON_VERSION"; fi
  if wanted cython; then fetch "$PYPI/c/cython/cython-$CYTHON_VERSION.tar.gz" "cython-$CYTHON_VERSION"; fi
  if wanted python-wasi; then
    fetch "https://github.com/WebAssembly/wasi-sdk/releases/download/wasi-sdk-$WASI_SDK_VERSION/$(wasi_sdk).tar.gz" "$(wasi_sdk)"
    clone_tag https://github.com/python/cpython "v$PYTHON_WASI_VERSION" "cpython-$PYTHON_WASI_VERSION" "$PYTHON_WASI_COMMIT"
  fi
}

wasi_sdk() { # folder (and archive name) of the wasi-sdk release for this machine
  case $(uname -m) in aarch64 | arm64) echo "wasi-sdk-$WASI_SDK_VERSION.0-arm64-linux" ;; *) echo "wasi-sdk-$WASI_SDK_VERSION.0-x86_64-linux" ;; esac
}

# One static library with the interpreter, its C extension modules and the frozen standard
# library: a web program that embeds Python is then a single module that needs no files.
build_python_wasi() {
  local P=$SRC/cpython-$PYTHON_WASI_VERSION B=$WORK/build/python-wasi S=$WORK/stage/all/python-wasi
  local V=${PYTHON_WASI_VERSION%.*}
  rm -rf "$B"; mkdir -p "$B/host" "$B/wasi"
  # Cross-compiling needs the same Python for this machine; it also compiles the standard library.
  (cd "$B/host" && "$P/configure" --disable-test-modules --without-ensurepip > configure.log &&
    make -j"$JOBS" python > make.log 2>&1) || { tail -n 40 "$B"/host/*.log; exit 1; }

  # No modules for what WASI lacks (sockets, terminals, processes), nor the big CJK tables.
  local m off=()
  for m in _codecs_cn _codecs_hk _codecs_iso2022 _codecs_jp _codecs_kr _codecs_tw _multibytecodec \
    _curses _lsprof _remote_debugging _socket _sqlite3 _ssl _zstd fcntl mmap termios; do off+=("py_cv_module_$m=n/a"); done
  (
    cd "$B/wasi"
    # No build paths or times in the objects, so builds are reproducible.
    export WASI_SDK_PATH=$SRC/$(wasi_sdk) SOURCE_DATE_EPOCH=1704067200
    export CONFIG_SITE=$P/Tools/wasm/wasi/config.site-wasm32-wasi
    export ac_cv_func_dlopen=no # no shared libraries: use CPython's stub instead of wasi-libc's libdl
    export CFLAGS="-g0 -ffile-prefix-map=$P=python -ffile-prefix-map=$B=build"
    env=$P/Tools/wasm/wasi-env
    sh "$env" "$P/configure" --host=wasm32-unknown-wasip1 --build="$("$P/config.guess")" \
      --with-build-python="$B/host/python" --prefix=/python --disable-test-modules --without-doc-strings \
      --without-ensurepip "${off[@]}" > configure.log 2>&1
    # The frozen standard library (freeze_stdlib.py) takes the place of an empty table.
    PYTHONHASHSEED=0 "$B/host/python" "$REPO/packages/python-wasi/freeze_stdlib.py" "$P/Lib" stdlib.c
    mkdir -p Python
    grep -q '^const struct _frozen \*PyImport_FrozenModules = NULL;$' "$P/Python/frozen.c" ||
      { echo "Python/frozen.c changed upstream" >&2; exit 1; }
    sed 's/^const struct _frozen \*PyImport_FrozenModules = NULL;$/extern const struct _frozen nativeforge_python_stdlib[];\nconst struct _frozen *PyImport_FrozenModules = nativeforge_python_stdlib;/' \
      "$P/Python/frozen.c" > frozen_nativeforge.c
    sh "$env" make -j"$JOBS" libpython"$V".a Modules/_decimal/libmpdec/libmpdec.a Modules/expat/libexpat.a > make.log 2>&1
    cc() { "$WASI_SDK_PATH/bin/clang" --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -O2 -g0 -DNDEBUG \
      -ffile-prefix-map="$P=python" -ffile-prefix-map="$B=build" -D_WASI_EMULATED_SIGNAL -D_WASI_EMULATED_GETPID \
      -D_WASI_EMULATED_PROCESS_CLOCKS -DPy_BUILD_CORE -I. -I"$P/Include" -I"$P/Include/internal" -I"$P/Python" -IPython "$@"; }
    cc -c frozen_nativeforge.c -o frozen_nativeforge.o
    cc -Wno-deprecated-declarations -c stdlib.c -o stdlib.o

    local ar=$WASI_SDK_PATH/bin/llvm-ar
    rm -rf "$S"; mkdir -p "$S/lib" "$S/include/python$V" "$S/share/licenses/python-wasi"
    { echo "create $S/lib/libpython$V.a"; echo "addlib libpython$V.a"
      find Modules -name '*.a' | LC_ALL=C sort | sed 's/^/addlib /'
      echo "addmod frozen_nativeforge.o"; echo "addmod stdlib.o"; echo save; echo end; } | "$ar" -M
    "$ar" dD "$S/lib/libpython$V.a" frozen.o
    "$ar" sD "$S/lib/libpython$V.a"
    # Include/internal too: the code Cython generates uses a few of those headers.
    cp "$P"/Include/*.h pyconfig.h "$S/include/python$V/"
    cp -r "$P/Include/cpython" "$P/Include/internal" "$S/include/python$V/"
  ) || { tail -n 40 "$B"/wasi/*.log; exit 1; }
  cp "$P/LICENSE" "$S/share/licenses/python-wasi/LICENSE"
  cp "$P/Modules/expat/COPYING" "$S/share/licenses/python-wasi/expat-COPYING"
}

stage_python_tools() {
  local S=$WORK/stage/all
  if wanted meson; then
    rm -rf "$S/meson"; mkdir -p "$S/meson/share/meson" "$S/meson/share/licenses/meson"
    cp "$SRC/meson-$MESON_VERSION/meson.py" "$S/meson/share/meson/"
    cp -r "$SRC/meson-$MESON_VERSION/mesonbuild" "$S/meson/share/meson/"
    cp "$SRC/meson-$MESON_VERSION/COPYING" "$S/meson/share/licenses/meson/"
  fi
  if wanted cython; then
    rm -rf "$S/cython"; mkdir -p "$S/cython/share/cython" "$S/cython/share/licenses/cython"
    cp "$SRC/cython-$CYTHON_VERSION/cython.py" "$S/cython/share/cython/"
    # The compiler and the .pxd declarations of libc, libcpp and CPython; Cython's own tests stay out.
    cp -r "$SRC/cython-$CYTHON_VERSION/Cython" "$S/cython/share/cython/"
    find "$S/cython/share/cython/Cython" -type d -name Tests -prune -exec rm -rf {} +
    cp "$SRC/cython-$CYTHON_VERSION/LICENSE.txt" "$SRC/cython-$CYTHON_VERSION/COPYING.txt" "$S/cython/share/licenses/cython/"
  fi
  # Byte-code caches are build-machine files: Python writes its own on the phone.
  find "$S" -name __pycache__ -prune -exec rm -rf {} +
}

# Header-only and post-build steps; cheap, so they also run with PACKAGE_ONLY=1.
finish_abi() { # abi
  local S=$WORK/stage/$1
  # EGL and OpenGL ES headers: Termux's ndk-sysroot package deletes them.
  rm -rf "$S/opengles"; mkdir -p "$S/opengles/include" "$S/opengles/lib"
  for d in EGL GLES GLES2 GLES3 KHR; do cp -r "$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/include/$d" "$S/opengles/include/"; done
  # raylib's fopen wrapper calls __real_fopen, which only exists when the final link uses
  # -Wl,--wrap=fopen. Ship a fallback so links without the flag still work (the member is
  # only pulled in when __real_fopen is unresolved, i.e. when the flag is missing).
  if ! "$LLVM/llvm-nm" "$S/raylib/lib/libraylib.a" 2>/dev/null | grep -q " T __real_fopen"; then
    mkdir -p "$WORK/build/$1/realfopen"
    printf '#include <stdio.h>\nFILE *__real_fopen(const char *path, const char *mode) { return fopen(path, mode); }\n' \
      > "$WORK/build/$1/realfopen/nf_real_fopen.c"
    "$LLVM/clang" --target=$(triple $1)$API -fPIC -O2 -c "$WORK/build/$1/realfopen/nf_real_fopen.c" \
      -o "$WORK/build/$1/realfopen/nf_real_fopen.o"
    "$LLVM/llvm-ar" rs "$S/raylib/lib/libraylib.a" "$WORK/build/$1/realfopen/nf_real_fopen.o"
  fi
  # pkg-config files carry the build machine's prefix; make them relocatable.
  find "$S" -path '*/lib/pkgconfig/*.pc' | while read -r pc; do
    sed -i -e 's|^prefix=.*|prefix=${pcfiledir}/../..|' -e '/^Requires.private: *glfw3/d' "$pc"
  done
  licenses "$1"
}

# Copies each project's license text into share/licenses/<package>/ of its stage dir.
licenses() { # abi
  local S=$WORK/stage/$1
  lic() { mkdir -p "$S/$1/share/licenses/$1"; cp "$2" "$S/$1/share/licenses/$1/$3"; }
  lic sdl3 "$SRC/SDL3-$SDL3_VERSION/LICENSE.txt" LICENSE.txt
  lic raylib "$SRC/raylib/LICENSE" LICENSE
  lic native-app-glue "$NDK/sources/android/native_app_glue/NOTICE" NOTICE
  lic opengles "$NDK/NOTICE" NDK-NOTICE
  lic sdl3-image "$SRC/SDL3_image-$SDL3_IMAGE_VERSION/LICENSE.txt" LICENSE.txt
  lic sdl3-ttf "$SRC/SDL3_ttf-$SDL3_TTF_VERSION/LICENSE.txt" LICENSE.txt
  lic sdl3-ttf "$SRC/freetype-$FREETYPE_VERSION/docs/FTL.TXT" freetype-FTL.TXT
  lic sdl3-mixer "$SRC/SDL3_mixer-$SDL3_MIXER_VERSION/LICENSE.txt" LICENSE.txt
  lic box2d "$SRC/box2d-$BOX2D_VERSION/LICENSE" LICENSE
  lic box3d "$SRC/box3d-$BOX3D_VERSION/LICENSE" LICENSE
  mkdir -p "$S/lua/share/licenses/lua"
  sed -n '/Copyright (C) 1994/,/\*\*\*\*\*/p' "$SRC/lua-$LUA_VERSION/src/lua.h" > "$S/lua/share/licenses/lua/LICENSE"
  lic sfml "$SRC/SFML-$SFML_VERSION/license.md" license.md
  lic sfml "$SRC/freetype-$FREETYPE_VERSION/docs/FTL.TXT" freetype-FTL.TXT
  lic sfml "$SRC/libogg-$OGG_VERSION/COPYING" libogg-COPYING
  lic sfml "$SRC/libvorbis-$VORBIS_VERSION/COPYING" libvorbis-COPYING
  lic sfml "$SRC/flac-$FLAC_VERSION/COPYING.Xiph" flac-COPYING.Xiph
  lic sfml "$SRC/mbedtls-$MBEDTLS_VERSION/LICENSE" mbedtls-LICENSE
  lic sfml "$SRC/libssh2-$LIBSSH2_VERSION/COPYING" libssh2-COPYING
  lic sfml "$SRC/harfbuzz-$HARFBUZZ_VERSION/COPYING" harfbuzz-COPYING
  lic sfml "$SRC/SheenBidi-$SHEENBIDI_VERSION/LICENSE" SheenBidi-LICENSE
}

package() {
  [ -z "$ONLY" ] && rm -rf "$OUT"; mkdir -p "$OUT"
  ONLY="$ONLY" SDL2_VERSION=$SDL2_VERSION SDL2_IMAGE_VERSION=$SDL2_IMAGE_VERSION SDL2_TTF_VERSION=$SDL2_TTF_VERSION \
  SDL2_MIXER_VERSION=$SDL2_MIXER_VERSION IMGUI_VERSION=$IMGUI_VERSION LVGL_VERSION=$LVGL_VERSION \
  SDL3_IMAGE_VERSION=$SDL3_IMAGE_VERSION SDL3_TTF_VERSION=$SDL3_TTF_VERSION SDL3_MIXER_VERSION=$SDL3_MIXER_VERSION \
  BOX2D_VERSION=$BOX2D_VERSION BOX3D_VERSION=$BOX3D_VERSION LUA_VERSION=$LUA_VERSION GLM_VERSION=$GLM_VERSION JSON_VERSION=$JSON_VERSION \
  RAYGUI_VERSION=$RAYGUI_VERSION ENTT_VERSION=$ENTT_VERSION FLECS_VERSION=$FLECS_VERSION MINIAUDIO_VERSION=$MINIAUDIO_VERSION SQLITE_VERSION=$SQLITE_VERSION NCURSES_VERSION=$NCURSES_VERSION SLINT_VERSION=$SLINT_VERSION \
  ALLEGRO_VERSION=$ALLEGRO_VERSION MESON_VERSION=$MESON_VERSION CYTHON_VERSION=$CYTHON_VERSION PYTHON_WASI_VERSION=$PYTHON_WASI_VERSION \
  ANDROID_BRIDGE_VERSION=$ANDROID_BRIDGE_VERSION MBEDTLS_VERSION=$MBEDTLS_VERSION WHISPER_VERSION=$WHISPER_VERSION \
  python3 - "$WORK/stage" "$OUT" "$SDL3_VERSION" "$RAYLIB_VERSION" "$SFML_VERSION" $ABIS <<'PY'
import hashlib, json, os, subprocess, sys
stage, out, sdl3, raylib, sfml, *abis = sys.argv[1:]
v = os.environ
arch = {"arm64-v8a": "aarch64", "armeabi-v7a": "arm", "x86_64": "x86_64", "x86": "i686"}
sfml_libs = ["system", "window", "network", "graphics", "audio"]
# Allegro add-ons, each after the ones it needs (the order libraries are preloaded in).
allegro_libs = ["allegro", "allegro_main", "allegro_color", "allegro_memfile", "allegro_primitives",
                "allegro_image", "allegro_font", "allegro_ttf", "allegro_audio", "allegro_acodec"]
specs = {
    "sdl3": dict(version=sdl3, description="Simple DirectMedia Layer 3 (Android backend, runs in the SDL host)",
                 build=dict(linkLibraries=["SDL3"], runtimeLibraries=["lib/libSDL3.so"])),
    "raylib": dict(version=raylib, description="raylib game library (OpenGL ES 2, NativeActivity)",
                   # raylib wraps fopen() to read APK assets; the wrap must happen at the final link.
                   build=dict(linkLibraries=["raylib", "EGL", "GLESv2", "OpenSLES", "android", "log", "m"],
                              linkFlags=["-Wl,--wrap=fopen"])),
    "sfml": dict(version=sfml, description="SFML 3: graphics, window, audio, network and system (NativeActivity)",
                 build=dict(linkLibraries=["sfml-" + m for m in reversed(sfml_libs)] + ["sfml-main", "android", "log", "EGL"],
                            runtimeLibraries=["lib/libsfml-%s.so" % m for m in sfml_libs])),
    "native-app-glue": dict(version="ndk-r27c", description="android_native_app_glue from the NDK (static)",
                            build=dict(linkLibraries=["native_app_glue", "android", "log"])),
    "opengles": dict(version="ndk-r27c", description="EGL and OpenGL ES 2/3 headers and libraries",
                     build=dict(linkLibraries=["EGL", "GLESv3", "GLESv2", "android", "log", "m"])),
    "sdl3-image": dict(version=v["SDL3_IMAGE_VERSION"], depends=["sdl3"],
                       description="SDL3_image: load PNG, JPEG, GIF, BMP, QOI, SVG... into SDL textures",
                       build=dict(linkLibraries=["SDL3_image"], runtimeLibraries=["lib/libSDL3_image.so"])),
    "sdl3-ttf": dict(version=v["SDL3_TTF_VERSION"], depends=["sdl3"],
                     description="SDL3_ttf: TrueType text rendering for SDL (FreeType inside)",
                     build=dict(linkLibraries=["SDL3_ttf"], runtimeLibraries=["lib/libSDL3_ttf.so"])),
    "sdl3-mixer": dict(version=v["SDL3_MIXER_VERSION"], depends=["sdl3"],
                       description="SDL3_mixer: play WAV, OGG, MP3, FLAC and MIDI music and sounds",
                       build=dict(linkLibraries=["SDL3_mixer"], runtimeLibraries=["lib/libSDL3_mixer.so"])),
    "box2d": dict(version=v["BOX2D_VERSION"], description="Box2D 3: 2D rigid body physics (C API, works from C and C++)",
                  build=dict(linkLibraries=["box2d", "m"])),
    "box3d": dict(version=v["BOX3D_VERSION"], description="Box3D 0.1 (alpha): 3D rigid body physics by the Box2D author (C API)",
                  build=dict(linkLibraries=["box3d", "m"])),
    "lua": dict(version=v["LUA_VERSION"], description="Lua 5.5 scripting language, embeddable from C and C++",
                build=dict(linkLibraries=["lua", "m"])),
    "sdl2": dict(version=v["SDL2_VERSION"], description="Simple DirectMedia Layer 2 (Android backend, runs in the SDL2 host)",
                 build=dict(includeDirs=["include", "include/SDL2"], linkLibraries=["SDL2"], runtimeLibraries=["lib/libSDL2.so"])),
    "sdl2-image": dict(version=v["SDL2_IMAGE_VERSION"], depends=["sdl2"],
                       description="SDL2_image: load PNG, JPEG, GIF, BMP, QOI, SVG... into SDL2 surfaces and textures",
                       build=dict(includeDirs=["include", "include/SDL2"], linkLibraries=["SDL2_image"], runtimeLibraries=["lib/libSDL2_image.so"])),
    "sdl2-ttf": dict(version=v["SDL2_TTF_VERSION"], depends=["sdl2"],
                     description="SDL2_ttf: TrueType text rendering for SDL2 (FreeType inside)",
                     build=dict(includeDirs=["include", "include/SDL2"], linkLibraries=["SDL2_ttf"], runtimeLibraries=["lib/libSDL2_ttf.so"])),
    "sdl2-mixer": dict(version=v["SDL2_MIXER_VERSION"], depends=["sdl2"],
                       description="SDL2_mixer: play WAV, OGG, MP3, FLAC and MIDI with SDL2",
                       build=dict(includeDirs=["include", "include/SDL2"], linkLibraries=["SDL2_mixer"], runtimeLibraries=["lib/libSDL2_mixer.so"])),
    "imgui": dict(version=v["IMGUI_VERSION"],
                  description="Dear ImGui: immediate-mode GUI with SDL2, SDL3, OpenGL ES 3 and Vulkan backends (C++)",
                  build=dict(linkLibraries=["imgui"], compileFlags=["-DIMGUI_IMPL_OPENGL_ES3"])),
    "vulkan": dict(version="ndk-r27c", description="Vulkan 1.3 headers and loader stub (the driver comes with Android)",
                   build=dict(linkLibraries=["vulkan", "android", "log", "m"])),
    "lvgl": dict(version=v["LVGL_VERSION"], depends=["sdl2"],
                 description="LVGL 9: widgets for touch apps (buttons, lists, tabs, charts, keyboard...) on SDL2 (C)",
                 build=dict(linkLibraries=["lvgl", "m"])),
    "ncursesw": dict(version=v["NCURSES_VERSION"].split("+")[0],
                    description="ncurses 6: text user interfaces in the terminal (windows, colors, keys, mouse, menus, forms)",
                    build=dict(linkLibraries=["formw", "menuw", "panelw", "ncursesw"])),
    "slint": dict(version=v["SLINT_VERSION"], depends=["sdl3"],
                  description="Slint: declarative UI in .slint files with a C++ API (software renderer on SDL3, slint_nativeforge.h)",
                  build=dict(includeDirs=["include/slint"], linkLibraries=["slint_cpp"],
                             runtimeLibraries=["lib/libslint_cpp.so"],
                             # .slint files become C++ headers on the phone before the C++ compiles.
                             generators=[dict(inputExtension="slint", program="bin/slint-compiler", output="{name}.h",
                                              arguments=["{input}", "-o", "{output}", "--depfile", "{depfile}",
                                                         "--embed-resources=embed-files", "--style", "material",
                                                         "--edition=" + ".".join(v["SLINT_VERSION"].split(".")[:2])])])),
    "allegro": dict(version=v["ALLEGRO_VERSION"], depends=["sdl2"],
                    description="Allegro 5: 2D graphics, fonts, images, sound and input for games (C), on SDL2",
                    build=dict(linkLibraries=list(reversed(allegro_libs)),
                               runtimeLibraries=["lib/lib%s.so" % m for m in allegro_libs])),
    "flecs": dict(version=v["FLECS_VERSION"],
                  description="flecs 4: fast entity-component-system with queries, systems, prefabs and relationships (C, C++17)",
                  build=dict(linkLibraries=["flecs", "dl", "m"])),
    "android-bridge": dict(version=v["ANDROID_BRIDGE_VERSION"],
                           description="Android APIs for C and C++: dialogs, file picker, speech, notifications, location, fingerprint, vibration, keystore...",
                           build=dict(linkLibraries=["nfandroid"], runtimeLibraries=["lib/libnfandroid.so"])),
    "mbedtls": dict(version=v["MBEDTLS_VERSION"],
                    description="Mbed TLS 3: TLS 1.2 and 1.3 for clients and servers, certificates, AES-GCM, SHA-2, elliptic curves (C)",
                    build=dict(linkLibraries=["mbedtls", "mbedx509", "mbedcrypto"])),
    "whisper": dict(version=v["WHISPER_VERSION"],
                    description="whisper.cpp: speech to text in 99 languages, without a network; needs a model file (C)",
                    build=dict(linkLibraries=["whisper", "log", "dl", "m"])),
    "sqlite3": dict(version=v["SQLITE_VERSION"],
                    description="SQLite 3: SQL database in a single file, with FTS5, R*Tree, JSON and math functions (C)",
                    build=dict(linkLibraries=["sqlite3", "dl", "m"])),
}
only = v.get("ONLY", "").split()
if only:
    # Satellites are rebuilt with their base package.
    groups = {"sdl2": ["sdl2", "sdl2-image", "sdl2-ttf", "sdl2-mixer"]}
    only = sorted({n for o in only for n in groups.get(o, [o])})
# Header-only packages: one archive for every ABI.
headers = {
    "glm": dict(version=v["GLM_VERSION"], description="GLM: vector and matrix math for graphics (C++, header-only)", build={}),
    "nlohmann-json": dict(version=v["JSON_VERSION"], description="JSON for Modern C++: read and write JSON (header-only)", build={}),
    "raygui": dict(version=v["RAYGUI_VERSION"], depends=["raylib"],
                   description="raygui: immediate-mode buttons, sliders and windows for raylib (header-only)", build={}),
    "entt": dict(version=v["ENTT_VERSION"], description="EnTT: fast entity-component-system for games (C++20, header-only)", build={}),
    "miniaudio": dict(version=v["MINIAUDIO_VERSION"], description="miniaudio: sound playback and capture in one header (C)",
                      build=dict(linkLibraries=["OpenSLES", "m"])),
    "stb": dict(version="2025", description="stb: image, font, Ogg Vorbis and noise single-file libraries (C)", build={}),
    # Python tools: no headers or libraries, a script the build system runs with Termux's python.
    "meson": dict(version=v["MESON_VERSION"], depends=["python"],
                  description="Meson build system (runs with Termux's python; installed for Meson projects)",
                  build=dict(includeDirs=[], libDirs=[], tools={"meson": "share/meson/meson.py"})),
    "cython": dict(version=v["CYTHON_VERSION"], depends=["python"],
                   description="Cython: Python with C types, compiled to C (for Meson projects; runs with Termux's python)",
                   build=dict(includeDirs=[], libDirs=[], tools={"cython": "share/cython/cython.py"})),
    # Installed by the web export for projects with Cython sources (WasiToolchain.PYTHON_PACKAGE).
    "python-wasi": dict(version=v["PYTHON_WASI_VERSION"],
                        description="Python for WebAssembly: the interpreter and standard library that web exports of Cython programs contain",
                        build=dict(includeDirs=["include/python" + v["PYTHON_WASI_VERSION"].rsplit(".", 1)[0]],
                                   linkLibraries=["python" + v["PYTHON_WASI_VERSION"].rsplit(".", 1)[0]])),
}
packages = []
if only:
    previous = json.load(open(os.path.join(out, "index.json")))["packages"]
    packages = [p for p in previous if p["name"] not in only]
def pack(name, spec, stage_dir, architecture):
    rel = "%s/%s-%s.tar.xz" % (architecture, name, spec["version"])
    archive = os.path.join(out, rel)
    os.makedirs(os.path.dirname(archive), exist_ok=True)
    os.makedirs(os.path.join(stage_dir, "lib"), exist_ok=True)
    # Python tools have no include/ (and an empty lib/).
    dirs = [d for d in ("include", "lib", "share", "bin") if os.path.isdir(os.path.join(stage_dir, d))]
    subprocess.run(["tar", "--sort=name", "--owner=0", "--group=0", "--numeric-owner", "--mtime=@0",
                    "-cJf", archive, "-C", stage_dir] + dirs, check=True)
    data = open(archive, "rb").read()
    packages.append(dict(name=name, version=spec["version"], description=spec["description"],
                         architecture=architecture, depends=spec.get("depends", []),
                         downloadUrl="asset:packages/" + rel,
                         sha256=hashlib.sha256(data).hexdigest(), sizeBytes=len(data),
                         format="tar.xz", target="isolated",
                         build=dict(dict(includeDirs=["include"], libDirs=["lib"]), **spec["build"])))
for abi in abis:
    for name, spec in specs.items():
        if not only or name in only:
            pack(name, spec, os.path.join(stage, abi, name), arch[abi])
for name, spec in headers.items():
    if not only or name in only:
        pack(name, spec, os.path.join(stage, "all", name), "all")
json.dump(dict(schemaVersion=1, packages=packages), open(os.path.join(out, "index.json"), "w"), indent=2)
print("wrote %d packages" % len(packages))
PY
}

fetch_sources
[ -n "${FETCH_ONLY:-}" ] && exit 0
# PACKAGE_ONLY=1 repacks an existing stage dir without rebuilding.
if [ -z "${PACKAGE_ONLY:-}" ]; then
  for abi in $ABIS; do
    if [ -z "$ONLY" ]; then build_abi "$abi"; build_extras "$abi"; fi
    if wanted sdl2 || wanted imgui; then build_sdl2 "$abi"; fi
    if wanted imgui; then
      # ImGui's SDL3 backend needs SDL3's headers; an ONLY run reads them from the bundled archive.
      if [ ! -d "$WORK/stage/$abi/sdl3/include" ]; then
        mkdir -p "$WORK/stage/$abi/sdl3-headers"
        tar -xJf "$OUT/$(python3 -c "print({'arm64-v8a':'aarch64','armeabi-v7a':'arm','x86_64':'x86_64'}['$abi'])")/sdl3-$SDL3_VERSION.tar.xz" \
          -C "$WORK/stage/$abi/sdl3-headers" include
        SDL3_STAGE=$WORK/stage/$abi/sdl3-headers build_imgui "$abi"
      else
        build_imgui "$abi"
      fi
    fi
    if wanted sqlite3; then build_sqlite "$abi"; fi
    if wanted flecs; then build_flecs "$abi"; fi
    if wanted mbedtls; then build_mbedtls "$abi"; fi
    if wanted whisper; then build_whisper "$abi"; fi
    if wanted android-bridge; then build_android_bridge "$abi"; fi
    if wanted slint; then build_slint "$abi"; fi
    if wanted ncursesw; then build_ncurses "$abi"; fi
    if wanted allegro; then
      # Allegro links SDL2; an ONLY run reads it from the bundled archive.
      if [ -f "$WORK/stage/$abi/sdl2/lib/libSDL2.so" ]; then
        build_allegro "$abi" "$WORK/stage/$abi/sdl2"
      else
        mkdir -p "$WORK/stage/$abi/sdl2-prebuilt"
        tar -xJf "$OUT/$(python3 -c "print({'arm64-v8a':'aarch64','armeabi-v7a':'arm','x86_64':'x86_64'}['$abi'])")/sdl2-$SDL2_VERSION.tar.xz" \
          -C "$WORK/stage/$abi/sdl2-prebuilt" include lib
        build_allegro "$abi" "$WORK/stage/$abi/sdl2-prebuilt"
      fi
    fi
    if wanted lvgl; then
      # LVGL's SDL driver needs SDL2's headers; an ONLY run reads them from the bundled archive.
      if [ -d "$WORK/stage/$abi/sdl2/include/SDL2" ]; then
        build_lvgl "$abi" "$WORK/stage/$abi/sdl2/include/SDL2"
      else
        mkdir -p "$WORK/stage/$abi/sdl2-headers"
        tar -xJf "$OUT/$(python3 -c "print({'arm64-v8a':'aarch64','armeabi-v7a':'arm','x86_64':'x86_64'}['$abi'])")/sdl2-$SDL2_VERSION.tar.xz" \
          -C "$WORK/stage/$abi/sdl2-headers" include
        build_lvgl "$abi" "$WORK/stage/$abi/sdl2-headers/include/SDL2"
      fi
    fi
  done
fi
[ -z "$ONLY" ] && stage_headers
if wanted meson || wanted cython; then stage_python_tools; fi
if [ -z "${PACKAGE_ONLY:-}" ] && wanted python-wasi; then build_python_wasi; fi
for abi in $ABIS; do
  [ -z "$ONLY" ] && finish_abi "$abi"
  wanted vulkan && stage_vulkan "$abi"
  licenses_new "$abi" 2>/dev/null || true
done
package
