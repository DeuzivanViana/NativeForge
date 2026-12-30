#!/usr/bin/env python3
"""Checks that a built IDE APK carries what package installs need.

The bundled library index (assets/packages/index.json) must be there, every archive it names
must be in the APK with the SHA-256 the index gives, and the templates of the exports and the `pkg`
command's entry point must be present. Each APK is built for one ABI: its native libraries and
bundled packages must be that ABI's only (plus the architecture-independent `all` packages). A packaging change (resource or asset
shrinking, an aapt ignore pattern, a renamed asset folder) then fails CI instead of failing on
the phone with "library not found" or a checksum error.

Usage: check-apk-packages.py <app.apk> <abi>   (abi: arm64-v8a, armeabi-v7a or x86_64)
"""
import hashlib
import json
import sys
import zipfile

# Android ABI -> directory of its bundled packages (Termux/Debian architecture name).
PACKAGE_ARCH = {"arm64-v8a": "aarch64", "armeabi-v7a": "arm", "x86_64": "x86_64"}


def main(path: str, abi: str) -> int:
    arch = PACKAGE_ARCH[abi]
    errors = []
    with zipfile.ZipFile(path) as apk:
        names = set(apk.namelist())
        try:
            index = json.loads(apk.read("assets/packages/index.json"))
        except KeyError:
            print("::error::assets/packages/index.json is missing from the APK")
            return 1
        packages = index.get("packages", [])
        if not packages:
            errors.append("the bundled index lists no packages")
        abis = set()
        for pkg in packages:
            url = pkg.get("downloadUrl", "")
            label = f"{pkg.get('name')} ({pkg.get('architecture')})"
            abis.add(pkg.get("architecture"))
            if not url.startswith("asset:"):
                errors.append(f"{label}: archive is not in the APK ({url})")
                continue
            entry = "assets/" + url[len("asset:"):]
            if entry not in names:
                errors.append(f"{label}: {entry} is missing")
                continue
            digest = hashlib.sha256(apk.read(entry)).hexdigest()
            if digest != pkg.get("sha256", "").lower():
                errors.append(f"{label}: {entry} has SHA-256 {digest}, the index says {pkg.get('sha256')}")
        if arch not in abis:
            errors.append(f"no bundled libraries for {arch}")
        if abis - {arch, "all"}:
            errors.append(f"the index lists packages for {sorted(abis - {arch, 'all'})}; this is the {abi} APK")
        other_assets = sorted({n.split("/")[2] for n in names if n.startswith("assets/packages/") and n.count("/") > 2} - {arch, "all"})
        if other_assets:
            errors.append(f"assets/packages/ has archives for {other_assets}; this is the {abi} APK")
        lib_abis = sorted({n.split("/")[1] for n in names if n.startswith("lib/") and n.count("/") > 1})
        if lib_abis != [abi]:
            errors.append(f"native libraries for {lib_abis}, expected only {abi}")
        for asset in ("runtime/template.apk", "runtime/bundle-skeleton.zip", "studio-template.zip"):
            if f"assets/{asset}" not in names:
                errors.append(f"assets/{asset} is missing (Export needs it)")
        dex = b"".join(apk.read(n) for n in names if n.startswith("classes") and n.endswith(".dex"))
        for cls in (b"Lio/nativeforge/app/cli/PkgMain;", b"Lio/nativeforge/core/packages/PackageManager;"):
            if cls not in dex:
                errors.append(f"{cls.decode()} is not in the dex (removed by R8?)")
    for error in errors:
        print(f"::error::{error}")
    if not errors:
        print(f"{len(packages)} bundled archives present and matching their SHA-256")
    return 1 if errors else 0


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[2] not in PACKAGE_ARCH:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1], sys.argv[2]))
