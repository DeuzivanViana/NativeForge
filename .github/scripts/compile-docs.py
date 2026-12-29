#!/usr/bin/env python3
"""Compiles and links the example projects of the documentation (site/docs/examples) with the NDK.

Each one is a real NativeForge project: its nativeforge.json says the packages, the runtime and the
standard. They are built as the built-in build does on the phone, for 64-bit and 32-bit ARM, so what
the documentation tells people to copy keeps compiling. Needs ANDROID_NDK_HOME (or ANDROID_NDK_ROOT).
"""
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

spec = importlib.util.spec_from_file_location("compile_examples", Path(__file__).with_name("compile-examples.py"))
common = importlib.util.module_from_spec(spec)
spec.loader.exec_module(common)

EXAMPLES = common.REPO / "site/docs/examples"
ENTRY = {"sdl3": "SDL_main", "sdl2": "SDL_main", "native_activity": "ANativeActivity_onCreate"}


def build(project: Path, arch: str, deps: list, bin_dir: Path, out: Path) -> bool:
    config = json.loads((project / "nativeforge.json").read_text())
    runtime = config["runtime"]
    shared = runtime != "console"
    target = f"--target={common.ABIS[arch]}{common.API_LEVEL}"
    flags = ["-O0", "-Wall", "-Wextra", "-Werror", "-DNATIVEFORGE=1", f"-DNATIVEFORGE_RUNTIME_{runtime.upper()}=1",
             f"-I{project / 'src'}", f"-I{project / 'include'}"] + (["-fPIC"] if shared else [])
    for package, root in deps:
        for folder in package["build"].get("includeDirs", []):
            flags += ["-isystem", str(root / folder)]
        flags += package["build"].get("compileFlags", [])
    out.mkdir(parents=True)
    objects = []
    for source in sorted((project / "src").rglob("*.c*")):
        cpp = source.suffix != ".c"
        objects.append(out / (source.name + ".o"))
        if not common.run([bin_dir / ("clang++" if cpp else "clang"), target, *flags,
                           f"-std={config['standard'] if cpp else 'c17'}", "-c", source, "-o", objects[-1]]):
            return False
    program = out / ("libmain.so" if shared else "main")
    link = [bin_dir / "clang++", target, *objects, "-o", program, "-Wl,--no-undefined", "-static-libstdc++"]
    link += ["-shared"] if shared else []
    link += ["-Wl,-u,ANativeActivity_onCreate"] if runtime == "native_activity" else []
    link += [f"-L{root / d}" for _, root in reversed(deps) for d in ["lib"]]
    for package, _ in reversed(deps):
        link += [f"-l{name}" for name in package["build"].get("linkLibraries", [])] + package["build"].get("linkFlags", [])
    if not common.run([*link, *config.get("linkerFlags", []), "-lm"]):
        return False
    if not shared:
        return True
    symbols = subprocess.run([bin_dir / "llvm-nm", "-D", "--defined-only", program], capture_output=True, text=True).stdout
    return f" {ENTRY[runtime]}\n" in symbols


def main() -> None:
    ndk = os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT")
    if not ndk:
        sys.exit("Set ANDROID_NDK_HOME to the NDK folder")
    bin_dir = Path(ndk) / "toolchains/llvm/prebuilt/linux-x86_64/bin"
    index = json.loads((common.PACKAGES / "index.json").read_text())
    failures = []
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(os.cpu_count()) as pool:
        work = Path(tmp)
        jobs = {}
        for project in sorted(p.parent for p in EXAMPLES.glob("*/nativeforge.json")):
            names = json.loads((project / "nativeforge.json").read_text()).get("packages", [])
            for arch in ("aarch64", "arm"):
                deps = [(p, common.unpack(p, work)) for p in common.resolve(index, names, arch)]
                jobs[f"{project.name} ({arch})"] = pool.submit(build, project, arch, deps, bin_dir, work / "out" / project.name / arch)
        for name, job in jobs.items():
            ok = job.result()
            print(("ok    " if ok else "FAIL  ") + name, flush=True)
            if not ok:
                failures.append(name)
    if failures or not jobs:
        sys.exit(f"{len(failures)} documentation example build(s) failed: {', '.join(failures)}")


if __name__ == "__main__":
    main()
