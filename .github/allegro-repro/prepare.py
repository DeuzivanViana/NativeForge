#!/usr/bin/env python3
"""Temporary: compiles Allegro test programs for x86_64 and writes launch specs."""
import json, os, shutil, subprocess, sys, tarfile
from pathlib import Path
repo = Path(__file__).resolve().parents[2]
out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
ndk = Path(os.environ["ANDROID_NDK_HOME"])
llvm = ndk / "toolchains/llvm/prebuilt/linux-x86_64"
cc = str(llvm / "bin/clang"); cxx = str(llvm / "bin/clang++")
work = Path(os.environ.get("RUNNER_TEMP", "/tmp")) / "ar-pkgs"
index = json.load(open(repo / "app/bundled-packages/index.json"))
def pkg(name):
    p = next(p for p in index["packages"] if p["name"] == name and p["architecture"] == "x86_64")
    d = work / name
    if not d.exists():
        d.mkdir(parents=True)
        tarfile.open(repo / "app/bundled-packages" / p["downloadUrl"].split("packages/", 1)[1]).extractall(d)
    return p, d
sdl, sdld = pkg("sdl2"); al, ald = pkg("allegro")
libs = []
shutil.copy(llvm / "sysroot/usr/lib/x86_64-linux-android/libc++_shared.so", out); libs.append("libc++_shared.so")
for p, d in ((sdl, sdld), (al, ald)):
    for r in p["build"]["runtimeLibraries"]:
        shutil.copy(d / r, out); libs.append(Path(r).name)
tpl = repo / "core/project/src/main/resources/io/nativeforge/core/project/templates"
progs = {
    "diag": (cc, repo / ".github/allegro-repro/diag.c", "c17"),
    "example-c": (cc, tpl / "allegro/main.c", "c17"),
    "example-cpp": (cxx, tpl / "allegro/main.cpp", "c++20"),
    "sdl2-control": (cc, tpl / "sdl2/main.c", "c17"),
    "unpatched-c": (cc, tpl / "allegro/main.c", "c17"),
}
# The same Allegro 5.2.11.3 built without the joystick patch, in its own folder.
und = work / "allegro-unpatched"
if not und.exists():
    und.mkdir(parents=True)
    tarfile.open(repo / ".github/allegro-repro/allegro-unpatched-x86_64.tar.xz").extractall(und)
(out / "unpatched").mkdir(exist_ok=True)
for r in al["build"]["runtimeLibraries"]:
    shutil.copy(und / r, out / "unpatched")
link = [f"-L{ald}/lib", f"-L{sdld}/lib"] + [f"-l{l}" for l in al["build"]["linkLibraries"]] + ["-lSDL2", "-llog", "-lm"]
dest = "/data/data/io.github.deuzivanviana.nativeforge/files/allegro-repro"
for name, (comp, src, std) in progs.items():
    text = src.read_text().replace("@PROJECT_NAME@", name)
    tmp = work / f"{name}{src.suffix}"; tmp.write_text(text)
    so = out / f"lib{name}.so"
    unpatched = name.startswith("unpatched")
    adir = und if unpatched else ald
    lnk = [f"-L{adir}/lib"] + link[1:]
    cmd = [comp, "--target=x86_64-linux-android24", f"-std={std}", "-fPIC", "-shared", "-g", "-o", str(so), str(tmp),
           f"-I{adir}/include", f"-I{sdld}/include", f"-I{sdld}/include/SDL2", "-Wl,--no-undefined"] + lnk
    if comp == cxx: cmd.append("-static-libstdc++") if False else None
    print(" ".join(cmd)); subprocess.run(cmd, check=True)
    spec = dict(runtime="sdl2", program=f"{dest}/lib{name}.so",
                preloadLibraries=[f"{dest}/unpatched/{l}" if unpatched and l.startswith("liballegro") else f"{dest}/{l}"
                                  for l in libs], workingDirectory=dest,
                environment={"HOME": dest, "TMPDIR": dest, "NATIVEFORGE_ERROR_FILE": f"{dest}/err-{name}.txt"})
    (out / f"spec-{name}.json").write_text(json.dumps(spec))
print(sorted(os.listdir(out)))
