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
adb shell "cp -r /data/local/tmp/ar/* $dest/ && chown -R $uid:$uid $dest && find $dest -type d -exec chmod 755 {} + && find $dest -type f -exec chmod 644 {} + && restorecon -R $dest"
adb shell ls -lZR $dest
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
    pos, idat, w = 8, b"", 0
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8]); body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR": w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
        if kind == b"IDAT": idat += body
        pos += 12 + n
    raw = zlib.decompress(idat); bpp = 4 if ctype == 6 else 3; stride = w * bpp
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f_, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0; b = prev[x]; c = prev[x - bpp] if x >= bpp else 0
            if f_ == 1: line[x] = (line[x] + a) & 255
            elif f_ == 2: line[x] = (line[x] + b) & 255
            elif f_ == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f_ == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line)); prev = line
    colors = {}
    for y in range(0, h, 4):
        for x in range(0, w, 4):
            px = rows[y][x * bpp:x * bpp + 3]; colors[px] = colors.get(px, 0) + 1
    top = sorted(colors.items(), key=lambda kv: -kv[1])[:6]
    print(f, len(data), "bytes", w, "x", h, "distinct colors:", len(colors), "top:", [(k.hex(), v) for k, v in top])
PY
