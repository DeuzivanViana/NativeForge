#!/usr/bin/env bash
# Runs app/src/androidTest on the running emulator and prints what failed.
# Usage: run-programs-test.sh <true|false>   (true: the debug build with the preview's target SDK)
set -uo pipefail

adb logcat -c || true
./gradlew :app:connectedX86_64DebugAndroidTest "-Pnativeforge.debugAsPreview=$1" --console=plain
status=$?
adb logcat -d > logcat.txt || true
# What Android refused to the app and its programs, next to the test results.
echo "::group::Crashes"
grep -E ' F (DEBUG|libc) *:|NFDIAG' logcat.txt | cut -c1-260 | head -400 || true
echo "::endgroup::"
echo "::group::SELinux denials and linker errors"
grep -E 'avc: +denied.*nativeforge|CANNOT LINK|linker +: ' logcat.txt | tail -60 || true
echo "::endgroup::"
exit $status
