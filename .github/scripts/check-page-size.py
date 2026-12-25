#!/usr/bin/env python3
"""Checks that the 64-bit native libraries of an APK work on phones with 16 KB memory pages.

Google Play refuses apps with other libraries, and one in the runtime template would reach every
exported app. Looks at the APK's own libraries, at those of an APK inside it (the runtime
template) and at the bundled packages. The rules are those of ElfPageAlignment (core/toolchain).

Usage: check-page-size.py <app.apk>
"""
import io
import struct
import sys
import tarfile
import zipfile

PAGE = 16384
PT_LOAD = 1
PT_GNU_RELRO = 0x6474E552
# The NDK's link stub: the library itself is part of Android, and exports leave the stub out.
LINK_STUBS = {"libvulkan.so"}


def problem(data: bytes):
    """Why a library is not ready for 16 KB pages, or None. 32-bit phones only have 4 KB pages."""
    if data[:4] != b"\x7fELF" or data[4] != 2:
        return None
    phoff, = struct.unpack_from("<Q", data, 32)
    phentsize, phnum = struct.unpack_from("<HH", data, 54)
    loads, relro_end = [], None
    for i in range(phnum):
        base = phoff + i * phentsize
        kind, = struct.unpack_from("<I", data, base)
        address, = struct.unpack_from("<Q", data, base + 16)
        size, align = struct.unpack_from("<QQ", data, base + 40)
        if kind == PT_LOAD:
            loads.append((address, address + size, align))
        elif kind == PT_GNU_RELRO:
            relro_end = address + size
    if any(align < PAGE for _, _, align in loads):
        return f"segments aligned to {min(align for _, _, align in loads)} bytes"
    if relro_end is not None and relro_end % PAGE and any(start < relro_end < end for start, end, _ in loads):
        return "writable data shares a 16 KB page with GNU_RELRO"
    return None


def libraries(name: str, data: bytes):
    """(path, content) of every library in an APK or a package archive, and in the APKs inside it."""
    if name.endswith(".apk"):
        with zipfile.ZipFile(io.BytesIO(data)) as apk:
            for entry in apk.namelist():
                if entry.endswith((".so", ".apk", ".tar.xz")):
                    for path, content in libraries(entry, apk.read(entry)):
                        yield (path if path == entry else f"{entry}: {path}"), content
    elif name.endswith(".tar.xz"):
        with tarfile.open(fileobj=io.BytesIO(data)) as archive:
            for member in archive:
                file_name = member.name.rsplit("/", 1)[-1]
                if member.isfile() and (file_name.endswith(".so") or ".so." in file_name):
                    yield member.name, archive.extractfile(member).read()
    else:
        yield name, data


def main(path: str) -> int:
    with open(path, "rb") as file:
        data = file.read()
    checked = errors = 0
    for name, content in libraries("app.apk", data):
        if name.rsplit("/", 1)[-1] in LINK_STUBS:
            continue
        checked += 1
        found = problem(content)
        if found:
            errors += 1
            print(f"::error::{name} is not ready for 16 KB pages: {found}")
    if not checked:
        print("::error::no native libraries found")
        return 1
    if not errors:
        print(f"{checked} native libraries checked")
    return 1 if errors else 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1]))
