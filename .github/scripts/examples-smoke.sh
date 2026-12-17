#!/usr/bin/env bash
# Creates, builds and starts the bundled examples on the running emulator with the release APK's
# own code (io.nativeforge.app.cli.ExamplesMain): the "New project" templates, every language
# and build system, built by the IDE's build and started as far as a device without a screen
# can (console programs run, graphical ones are loaded). Like install-smoke.sh it runs with
# app_process as the shell user in a scratch prefix, so the APK needs no install or signature.
# Usage: examples-smoke.sh <app.apk> [--shard <index>/<count>] [template-id ...]
set -euo pipefail

apk=$1
shift
remote_apk=/data/local/tmp/nativeforge.apk
files=/data/local/tmp/nf
prefix=$files/usr

adb push "$apk" "$remote_apk" > /dev/null
adb shell "rm -rf $files && mkdir -p $prefix $files/home"

# Runs io.nativeforge.app.cli.<main> <args> on the device; prints its output and its exit code.
app() {
  local main=$1
  shift
  adb shell "cd $files && PREFIX=$prefix HOME=$files/home NATIVEFORGE_APK=$remote_apk CLASSPATH=$remote_apk \
    /system/bin/app_process -Xnoimage-dex2oat /system/bin io.nativeforge.app.cli.$main $*; echo exit=\$?" | tr -d '\r'
}

echo "::group::Compiler toolchain and python (from Termux)"
app PkgMain install clang lld cmake ninja make pkg-config ndk-sysroot libc++ ccache python | tee "$RUNNER_TEMP/pkg.txt"
grep -q '^exit=0$' "$RUNNER_TEMP/pkg.txt" || { echo "::error::installing the toolchain failed"; exit 1; }
echo "::endgroup::"

app ExamplesMain "$@" | tee "$RUNNER_TEMP/examples.txt"

{
  echo "### Examples on the emulator ($*)"
  echo ""
  echo '```'
  grep -E '^(PASSED|BUILT|BUILD-FAILED|RUN-FAILED|Done:)' "$RUNNER_TEMP/examples.txt" || true
  echo '```'
} >> "${GITHUB_STEP_SUMMARY:-/dev/stdout}"
if ! grep -q '^exit=0$' "$RUNNER_TEMP/examples.txt"; then
  # Native crashes (a compiler that died with a signal, a program that crashed) leave their
  # backtrace in the crash log; memory and CPUs say what the emulator had to work with.
  echo "::group::Crash log, memory and CPUs of the emulator"
  adb logcat -d -b crash | tr -d '\r' || true
  adb shell "head -n 3 /proc/meminfo; nproc" | tr -d '\r' || true
  echo "::endgroup::"
  echo "::error::some examples did not build or start"
  exit 1
fi
