#!/usr/bin/env bash
# Temporary: runs Allegro programs in the SDL2 host on the emulator and prints their log.
# Usage: allegro-repro.sh <app.apk> <dir with lib*.so and spec-*.json>
set -uo pipefail
apk=$1 dir=$2
pkg=io.github.deuzivanviana.nativeforge
adb root >/dev/null; sleep 3; adb wait-for-device
adb install -r "$apk" | tail -1
adb shell monkey -p $pkg -c android.intent.category.LAUNCHER 1 >/dev/null 2>&1; sleep 8
adb shell am force-stop $pkg
dest=/data/data/$pkg/files/allegro-repro
adb shell "rm -rf /data/local/tmp/ar $dest && mkdir -p /data/local/tmp/ar $dest"
adb push "$dir"/. /data/local/tmp/ar/ >/dev/null
uid=$(adb shell stat -c %u /data/data/$pkg | tr -d '\r')
adb shell "cp /data/local/tmp/ar/* $dest/ && chown -R $uid:$uid $dest && chmod 755 $dest && chmod 644 $dest/* && restorecon -R $dest"
adb shell ls -lZ $dest
for spec in "$dir"/spec-*.json; do
  name=$(basename "$spec" .json)
  echo "::group::$name"
  adb logcat -c
  adb shell "am start -W -n $pkg/io.nativeforge.feature.runner.Sdl2ProgramActivity --es io.nativeforge.runner.LAUNCH_SPEC \"\$(cat $dest/$(basename "$spec"))\""
  for s in 2 4 6 8 10; do
    sleep 2
    echo "t=${s}s runner pid: $(adb shell pidof $pkg:runner | tr -d '\r')"
    [ $s = 4 ] && adb exec-out screencap -p > "$RUNNER_TEMP/$name.png"
  done
  echo "error file:"; adb shell cat $dest/err-${name#spec-}.txt 2>&1
  adb logcat -d -v time | grep -v -E "^\S+ \S+ [VD]/" | grep -i -E "NFDIAG|Program|SDL|allegro|nativeforge|runner|DEBUG|crash|fatal|signal|linker|AndroidRuntime|libc|Abort|backtrace|#[0-9]+ pc" | tail -150
  adb shell am force-stop $pkg
  echo "::endgroup::"
done
python3 - "$RUNNER_TEMP" <<'PY'
import sys, glob, zlib, struct
for f in sorted(glob.glob(sys.argv[1] + "/spec-*.png")):
    data = open(f, "rb").read()
    print(f, len(data), "bytes")
PY
