#!/usr/bin/env python3
"""Builds exported Android Studio projects with Gradle and compares them with NativeForge's own APKs.

Usage: build-studio-projects.py <folder with the exports> <aapt2>

The folder is the NF_STUDIO_OUT of RealStudioExportTest: `<project>-android-studio.zip` and
`<project>.apk`, NativeForge's own export of the same project and settings. Each project must build
its debug and release APKs and its app bundle, and the release APK must have the same manifest,
launch specification, assets and native libraries as NativeForge's.
"""
import json
import re
import subprocess
import sys
import zipfile
from pathlib import Path

ABIS = ("arm64-v8a", "armeabi-v7a", "x86_64")
LAUNCH_SPEC = "assets/nativeforge/launch.json"
# Written by Gradle, or generated for the program at its first start.
IGNORED_ASSETS = re.compile(r"assets/(dexopt/.*|THIRD_PARTY_LICENSES\.txt)")


def manifest(aapt2: str, apk: Path) -> list[str]:
    """The manifest as text, without line numbers and resource ids, which differ from build to build."""
    text = subprocess.run([aapt2, "dump", "xmltree", "--file", "AndroidManifest.xml", str(apk)],
                          check=True, capture_output=True, text=True).stdout
    text = re.sub(r" \(line=\d+\)", "", text)
    text = re.sub(r'(?m) \(Raw: ".*"\)$', "", text)
    # The SDK the app was compiled with, which Android does not look at.
    text = re.sub(r"(?m)^.*(compileSdkVersion|platformBuildVersion).*\n", "", text)
    text = re.sub(r"@0x7f[0-9a-f]{6}", "@resource", text)
    # The order of <uses-sdk>, <uses-permission> and the like has no meaning.
    head, *elements = re.split(r"(?m)^(?=      E: )", text)
    return "".join([head, *sorted(elements)]).splitlines()


def libraries(names: list[str], abi: str) -> set[str]:
    return {n.rsplit("/", 1)[1] for n in names if n.startswith(f"lib/{abi}/")}


def compare(aapt2: str, ours: Path, built: Path, universal: Path) -> list[str]:
    problems = []
    expected, actual = manifest(aapt2, ours), manifest(aapt2, built)
    if expected != actual:
        import difflib
        problems += ["the manifests differ:"] + list(difflib.unified_diff(expected, actual, "NativeForge", "Gradle", lineterm="", n=1))
    with zipfile.ZipFile(ours) as a, zipfile.ZipFile(built) as b, zipfile.ZipFile(universal) as u:
        if json.loads(a.read(LAUNCH_SPEC)) != json.loads(b.read(LAUNCH_SPEC)):
            problems += ["the launch specifications differ:", a.read(LAUNCH_SPEC).decode(), b.read(LAUNCH_SPEC).decode()]
        assets = [{n: z.getinfo(n).CRC for n in z.namelist() if n.startswith("assets/") and n != LAUNCH_SPEC and not IGNORED_ASSETS.fullmatch(n)}
                  for z in (a, b)]
        if assets[0] != assets[1]:
            problems.append(f"different assets: {sorted(set(assets[0].items()) ^ set(assets[1].items()))}")
        wanted, found = libraries(a.namelist(), "arm64-v8a"), libraries(b.namelist(), "arm64-v8a")
        if wanted != found:
            problems.append(f"NativeForge's libraries: {sorted(wanted)}; Gradle's: {sorted(found)}")
        architectures = {n.split("/")[1] for n in u.namelist() if n.startswith("lib/")}
        if architectures != set(ABIS):
            problems.append(f"the universal APK has {sorted(architectures)}")
        for abi in ABIS:
            if libraries(u.namelist(), abi) != found:
                problems.append(f"{abi} has other libraries than arm64-v8a: {sorted(libraries(u.namelist(), abi))}")
    return problems


def main() -> int:
    folder, aapt2 = Path(sys.argv[1]).resolve(), sys.argv[2]
    page_size = Path(__file__).with_name("check-page-size.py")
    failed = False
    archives = sorted(folder.glob("*-android-studio.zip"))
    if not archives:
        sys.exit(f"No exported projects in {folder}")
    for archive in archives:
        name = archive.name.removesuffix("-android-studio.zip")
        # unzip keeps the mode of gradlew, which zipfile does not.
        subprocess.run(["unzip", "-qo", str(archive), "-d", str(folder / "projects")], check=True)
        project = folder / "projects" / name
        print(f"::group::{name}", flush=True)
        built = subprocess.run(["./gradlew", "--stacktrace", "assembleDebug", "assembleRelease", "bundleRelease"], cwd=project).returncode == 0
        problems = [] if built else ["the Gradle build failed"]
        if built:
            release = project / "app/build/outputs/apk/release"
            universal = release / "app-universal-release.apk"
            problems += compare(aapt2, folder / f"{name}.apk", release / "app-arm64-v8a-release.apk", universal)
            if subprocess.run([sys.executable, str(page_size), str(universal)]).returncode != 0:
                problems.append("not ready for 16 KB pages")
        print("::endgroup::", flush=True)
        print("\n  ".join([f"{'FAILED' if problems else 'ok'}: {name}"] + problems), flush=True)
        failed |= bool(problems)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
