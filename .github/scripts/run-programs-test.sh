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
