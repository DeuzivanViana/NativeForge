#!/usr/bin/env bash
# Runs app/src/androidTest on the running emulator and prints what failed.
# Usage: run-programs-test.sh <page size>   (the emulator's memory page size: 4096 or 16384)
set -uo pipefail

# Android 8 has no getconf, and only 4 KB pages.
page_size=$(adb shell getconf PAGE_SIZE 2>/dev/null | tr -d '\r' | grep -Eo '^[0-9]+$' || echo 4096)
if [ "$page_size" != "$1" ]; then
  echo "::error::the emulator has $page_size-byte memory pages, expected $1"
  exit 1
fi
if [ "$page_size" = 16384 ]; then
  # Termux's libandroid-spawn.so, which ccache and CMake need, is linked for 4 KB, on phones too: let
  # the linker adapt it, or nothing could be built here. This hides that the IDE itself cannot build
  # on such phones yet. NativeForge's own libraries never need it: check-page-size.py sees to it.
  adb root
  adb wait-for-device
  adb shell setprop bionic.linker.16kb.app_compat.enabled true
  adb unroot
  adb wait-for-device
fi

if [ "$(adb shell getprop ro.build.version.sdk | tr -d '\r')" = 29 ]; then
  # The Android 10 emulator sometimes starts apps with a heap of 16 MB in spite of the workflow's
  # heap-size, and then no package can be unpacked. Set the size and start the app process again.
  adb root
  adb wait-for-device
  adb shell stop
  adb shell setprop sys.boot_completed 0
  adb shell setprop dalvik.vm.heapsize 256m
  adb shell setprop dalvik.vm.heapgrowthlimit 256m
  adb shell start
  if ! timeout 180 adb shell 'while [ "$(getprop sys.boot_completed)" != 1 ]; do sleep 1; done'; then
    echo "::error::Android did not start again"
    exit 1
  fi
  adb unroot
  adb wait-for-device
  adb shell input keyevent 82 || true
fi

adb logcat -c || true
./gradlew :app:connectedX86_64DebugAndroidTest --console=plain
status=$?
adb logcat -d > logcat.txt || true
# What Android refused to the app and its programs, next to the test results.
echo "::group::Crashes"
grep -E ' F (DEBUG|libc) *:' logcat.txt | cut -c1-260 | head -200 || true
echo "::endgroup::"
echo "::group::SELinux denials and linker errors"
grep -E 'avc: +denied.*nativeforge|CANNOT LINK|linker +: ' logcat.txt | tail -60 || true
echo "::endgroup::"
exit $status
