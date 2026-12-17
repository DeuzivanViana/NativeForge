#!/usr/bin/env bash
# Installs packages with the release APK on the running emulator, the way the phone does:
# bundled libraries from the APK, then the compiler toolchain from Termux, then builds and
# runs a C program with it.
#
# It drives the terminal's `pkg` command (io.nativeforge.app.cli.PkgMain), which is the app's
# own install code (PackageManager, the bundled index read from the APK, the Termux source)
# after R8, exactly as users get it. It runs with app_process as the shell user, in a scratch
# prefix under /data/local/tmp, so the APK does not even need to be signed or installed.
# Usage: install-smoke.sh <app.apk>
set -euo pipefail

apk=$1
remote_apk=/data/local/tmp/nativeforge.apk
files=/data/local/tmp/nf
prefix=$files/usr

adb push "$apk" "$remote_apk" > /dev/null
adb shell "rm -rf $files && mkdir -p $prefix $files/home"

# Runs `pkg <args>` on the device; fails when pkg does not exit with 0.
pkg() {
  local out
  out=$(adb shell "cd $files && PREFIX=$prefix HOME=$files/home NATIVEFORGE_APK=$remote_apk CLASSPATH=$remote_apk \
    /system/bin/app_process -Xnoimage-dex2oat /system/bin io.nativeforge.app.cli.PkgMain $*; echo pkg-exit=\$?" | tr -d '\r')
  echo "$out"
  if ! grep -q '^pkg-exit=0$' <<< "$out"; then
    echo "::error::pkg $* failed"
    return 1
  fi
}

on_device() { adb shell "$1" | tr -d '\r'; }

require() { # <path on device> <what it is>
  if ! adb shell "test -e $1"; then
    echo "::error::$2 is missing after the install ($1)"
    exit 1
  fi
}

echo "::group::Bundled libraries (from the APK, no network)"
start=$(date +%s)
pkg install sdl2 lvgl ncursesw raylib sqlite3
require "$files/android-libs/lvgl/include" "LVGL's headers"
require "$files/android-libs/sdl2/include" "SDL2's headers"
require "$files/android-libs/ncursesw/lib/libncursesw.a" "ncursesw"
bundled=$(( $(date +%s) - start ))
echo "::endgroup::"

echo "::group::Compiler toolchain (from Termux)"
start=$(date +%s)
pkg install clang lld cmake ninja make pkg-config ndk-sysroot libc++ ccache
require "$prefix/bin/clang" "clang"
require "$prefix/bin/ld.lld" "ld.lld"
require "$prefix/bin/cmake" "cmake"
require "$prefix/bin/ninja" "ninja"
require "$prefix/bin/clang.cfg" "clang's config (written by ClangToolchain.prepare)"
toolchain=$(( $(date +%s) - start ))
echo "::endgroup::"

echo "::group::Build and run a C program with the installed clang"
env="cd $files/home && PATH=$prefix/bin:/system/bin LD_LIBRARY_PATH=$prefix/lib TMPDIR=$prefix/tmp"
adb shell "mkdir -p $prefix/tmp && printf '#include <stdio.h>\nint main(void) { puts(\"hello from nativeforge\"); return 0; }\n' > $files/home/hello.c"
on_device "$env clang --version"
on_device "$env clang -fuse-ld=lld hello.c -o hello; echo cc-exit=\$?" | tee "$RUNNER_TEMP/cc.txt"
grep -q '^cc-exit=0$' "$RUNNER_TEMP/cc.txt" || { echo "::error::clang could not build a C program"; exit 1; }
output=$(on_device "cd $files/home && ./hello")
echo "$output"
[ "$output" = "hello from nativeforge" ] || { echo "::error::the program built by clang did not run"; exit 1; }
echo "::endgroup::"

echo "::group::Link bundled static libraries and zlib the way exported apps need"
# clang.cfg puts -L<prefix>/lib before every command line flag, and that folder has Termux's
# shared ncurses (libformw.so.6...) and zlib (libz.so.1), which exported apps do not contain.
# core/build therefore links package libraries by path (PackageLibraries) and -lz against the
# device's own libz.so. Build the same way here and check what the program would load.
nc=$files/android-libs/ncursesw
cat > "$RUNNER_TEMP/tui.c" <<'C'
#include <stdio.h>
#include <form.h>
#include <menu.h>
#include <panel.h>
const char *zlibVersion(void);
int main(void) {
    printf("%s zlib %s %d\n", curses_version(), zlibVersion(), new_form != 0 && new_menu != 0 && new_panel != 0);
    return 0;
}
C
adb push "$RUNNER_TEMP/tui.c" "$files/home/tui.c" > /dev/null
link_needed() { # <output> <link arguments...>: links tui.c, writes its NEEDED entries; fails when clang does
  local out=$1; shift
  on_device "$env clang -fuse-ld=lld tui.c -I$nc/include -o $out $*; echo cc-exit=\$?" | tee "$RUNNER_TEMP/cc.txt"
  grep -q '^cc-exit=0$' "$RUNNER_TEMP/cc.txt" || return 1
  adb pull "$files/home/$out" "$RUNNER_TEMP/$out" > /dev/null
  readelf -d "$RUNNER_TEMP/$out" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' > "$RUNNER_TEMP/$out.needed"
  echo "$out needs: $(tr '\n' ' ' < "$RUNNER_TEMP/$out.needed")"
}
# Before: found by name. Shows which copies the search picks; for comparison only.
link_needed tui-searched "-L$nc/lib -lformw -lmenuw -lpanelw -lncursesw -lz" || echo "(searching by name did not link)"
# Now: package libraries by path, zlib from the device, as core/build does.
link_needed tui "$nc/lib/libformw.a $nc/lib/libmenuw.a $nc/lib/libpanelw.a $nc/lib/libncursesw.a /system/lib64/libz.so" ||
  { echo "::error::clang could not link the ncurses program by path"; exit 1; }
unexpected=$(grep -vxE 'lib(c|m|dl|log|z)\.so' "$RUNNER_TEMP/tui.needed" || true)
if [ -n "$unexpected" ]; then
  echo "::error::the program needs libraries an exported app does not contain: $unexpected"
  exit 1
fi
output=$(on_device "cd $files/home && ./tui")
echo "$output"
grep -q ' 1$' <<< "$output" || { echo "::error::the statically linked ncurses program did not run"; exit 1; }
echo "::endgroup::"

echo "::group::Meson sets up a full-screen (NativeActivity) project"
# core/build's MesonBuildSystem writes NativeForge's flags into a Meson native file. Meson builds
# and RUNS a test program with them before anything else ("sanity check"), so the link arguments
# of a full-screen program must also give a program that starts. Same order as nativeFile().
# Python's lzma module and cmake must keep working with the same environment.
pkg install python meson box3d
meson=$files/android-libs/meson/share/meson/meson.py
require "$meson" "Meson"
require "$prefix/bin/python" "python"
ray=$files/android-libs/raylib
box=$files/android-libs/box3d
proj=$files/home/na-meson
abi=$(adb shell getprop ro.product.cpu.abi | tr -d '\r')
case "$abi" in x86_64) triple=x86_64-linux-android ;; arm64-v8a) triple=aarch64-linux-android ;; *) triple=$abi ;; esac
q() { printf "'%s'" "$1"; }
list() { local out="" a; for a in "$@"; do out="$out${out:+, }$(q "$a")"; done; printf '[%s]' "$out"; }
compile_args=(--target=${triple}24 --sysroot=$files -fPIC -DNATIVEFORGE=1 -DNATIVEFORGE_RUNTIME_NATIVE_ACTIVITY=1
  -I$proj/src -isystem $ray/include -isystem $box/include)
link_args=(-L$box/lib -Wl,-rpath,$box/lib -L$ray/lib -Wl,-rpath,$ray/lib --target=${triple}24 --sysroot=$files
  -L$prefix/lib -Wl,-rpath,$prefix/lib -fuse-ld=lld -Wl,--no-undefined -Wl,-u,ANativeActivity_onCreate
  $box/lib/libbox3d.a -lm $ray/lib/libraylib.a -lEGL -lGLESv2 -lOpenSLES -landroid -llog -lm -Wl,--wrap=fopen -lm)
cat > "$RUNNER_TEMP/native.ini" <<INI
[binaries]
c = $(list "$prefix/bin/ccache" "$prefix/bin/clang")
cpp = $(list "$prefix/bin/ccache" "$prefix/bin/clang++")
pkg-config = $(q "$prefix/bin/pkg-config")

[properties]
nativeforge = true

[built-in options]
c_args = $(list "${compile_args[@]}")
cpp_args = $(list "${compile_args[@]}")
c_link_args = $(list "${link_args[@]}")
cpp_link_args = $(list "${link_args[@]}")
INI
cat "$RUNNER_TEMP/native.ini"
cat > "$RUNNER_TEMP/meson.build" <<'MESON'
project('na_meson', 'c', 'cpp')
if meson.get_external_property('nativeforge', false)
  shared_library('main', 'src/main.c')
else
  executable('main', 'src/main.c')
endif
MESON
cat > "$RUNNER_TEMP/main.c" <<'C'
#include "raylib.h"
int main(void) { InitWindow(0, 0, "na"); CloseWindow(); return 0; }
C
adb shell "rm -rf $proj && mkdir -p $proj/src" 
adb push "$RUNNER_TEMP/native.ini" "$proj/native.ini" > /dev/null
adb push "$RUNNER_TEMP/meson.build" "$proj/meson.build" > /dev/null
adb push "$RUNNER_TEMP/main.c" "$proj/src/main.c" > /dev/null
# Which system libraries the app preloads for built programs (core/toolchain's LibraryConflicts),
# decided on this device's own libraries: Meson runs a test program linked with Android's
# graphics libraries, whose libunwindstack must not get Termux's liblzma.so.
libs="$RUNNER_TEMP/device-libs"
rm -rf "$libs" && mkdir -p "$libs/prefix" "$libs/system"
for name in $(on_device "ls $prefix/lib"); do
  case "$name" in lib*.so) ;; *) continue ;; esac
  if adb shell "test -f /system/lib64/$name"; then
    # exec-out cat follows symlinks (Termux's liblzma.so points to liblzma.so.5.x).
    adb exec-out cat "$prefix/lib/$name" > "$libs/prefix/$name"
    adb exec-out cat "/system/lib64/$name" > "$libs/system/$name"
  fi
done
ls "$libs/prefix"
NF_DEVICE_LIBS="$libs" ./gradlew :core:toolchain:test --tests '*LibraryConflictsDeviceTest*' --rerun --console=plain -q
preload=$(sed 's|^|/system/lib64/|' "$libs/system-first.txt" | paste -sd: -)
echo "LD_PRELOAD=$preload"
menv="cd $proj && LD_PRELOAD=$preload PATH=$prefix/bin:/system/bin LD_LIBRARY_PATH=$prefix/lib TMPDIR=$prefix/tmp PYTHONHOME=$prefix HOME=$files/home"
on_device "$menv python $meson setup --native-file native.ini build-na; echo setup-exit=\$?" | tee "$RUNNER_TEMP/meson.txt"
if ! grep -q '^setup-exit=0$' "$RUNNER_TEMP/meson.txt"; then
  on_device "tail -80 $proj/build-na/meson-logs/meson-log.txt"
  echo "::error::meson setup failed for a NativeActivity project"
  exit 1
fi
on_device "$menv ninja -C build-na; echo ninja-exit=\$?" | tee "$RUNNER_TEMP/ninja.txt"
grep -q '^ninja-exit=0$' "$RUNNER_TEMP/ninja.txt" || { echo "::error::ninja failed for a NativeActivity Meson project"; exit 1; }
# Termux's own programs keep their liblzma (xz) and the rest of the prefix with these preloads.
on_device "$menv python -c 'import lzma; assert lzma.decompress(lzma.compress(b\"x\")) == b\"x\"'; echo py-exit=\$?" | tee "$RUNNER_TEMP/py.txt"
grep -q '^py-exit=0$' "$RUNNER_TEMP/py.txt" || { echo "::error::python's lzma module failed with the preloads for built programs"; exit 1; }
on_device "$menv cmake --version; echo cmake-exit=\$?" | tee "$RUNNER_TEMP/cmake.txt"
grep -q '^cmake-exit=0$' "$RUNNER_TEMP/cmake.txt" || { echo "::error::cmake failed with the preloads for built programs"; exit 1; }
echo "::endgroup::"

{
  echo "### Package install smoke test (emulator)"
  echo ""
  echo "Bundled libraries: ${bundled}s. Toolchain from Termux: ${toolchain}s. clang built and ran a C program,"
  echo "and an ncurses + zlib program linked by path needs only Android's libraries."
} >> "${GITHUB_STEP_SUMMARY:-/dev/stdout}"
