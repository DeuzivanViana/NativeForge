#!/usr/bin/env python3
"""Checks that the core modules call nothing that the oldest supported Android lacks.

core/* is compiled against the JDK, and its tests run on it, so a method that only newer Android
versions have (InputStream.readNBytes, for example) is found by neither: it fails on older phones.
Lint checks the Android modules only. This reads the classes of core/* from an APK, after D8 has
replaced what it can, and looks up what they use of Java and Android in the SDK's list of versions.

Usage: check-android-api.py <app.apk>   (needs ANDROID_HOME with a platform and build tools)
"""
import glob
import os
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ElementTree
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CONFIG = os.path.join(ROOT, "build-logic/convention/src/main/kotlin/io/nativeforge/buildlogic/NativeForgeConfig.kt")
CHECKED = "Lio/nativeforge/core/"
NOT_CHECKED = "Lio/nativeforge/core/ui/"  # an Android module: lint's
# An instruction's class, and its member when it has one: "Ljava/io/File;.isFile:()Z".
REFERENCE = re.compile(r"(L(?:java|javax|android)/[\w/$]+;)(?:\.([\w$<>]+):(\S+))?")
# They inherit setLength() and others from a class that is not public, which the list leaves out.
HIDDEN_PARENT = {"java/lang/StringBuilder", "java/lang/StringBuffer"}


def level(value):
    return int(value.split(".")[0])


def read_versions(path):
    """Class name -> (since, member -> since, [(parent, since)])."""
    classes = {}
    for node in ElementTree.parse(path).getroot().iter("class"):
        since = level(node.get("since", "1"))
        members, parents = {}, []
        for child in node:
            version = level(child.get("since", str(since)))
            if child.tag in ("extends", "implements"):
                parents.append((child.get("name"), version))
            elif child.tag in ("method", "field"):
                members[child.get("name")] = version
        classes[node.get("name")] = (since, members, parents)
    return classes


def since(classes, owner, member):
    """The first Android version with [member] in [owner] or what it inherits from; None when none has it."""
    if owner not in classes:
        return None
    own, members, parents = classes[owner]
    found = [members[member]] if member in members else []
    for parent, version in parents:
        inherited = since(classes, parent, member)
        if inherited is not None:
            found.append(max(inherited, version))
    return max(own, min(found)) if found else None


def newest(pattern):
    paths = glob.glob(os.path.join(os.environ["ANDROID_HOME"], pattern))
    if not paths:
        sys.exit(f"Not found in ANDROID_HOME: {pattern}")
    return max(paths, key=lambda path: [int(n) for n in re.findall(r"\d+", os.path.relpath(path, os.environ["ANDROID_HOME"]))])


def references(dexdump, apk):
    """(class that uses it, owner, member or None) for every checked class of [apk]."""
    with tempfile.TemporaryDirectory() as folder, zipfile.ZipFile(apk) as archive:
        for name in archive.namelist():
            if not re.fullmatch(r"classes\d*\.dex", name):
                continue
            dump = subprocess.Popen(
                [dexdump, "-d", archive.extract(name, folder)], stdout=subprocess.PIPE, text=True, errors="replace"
            )
            user = None
            for line in dump.stdout:
                if line.startswith("  Class descriptor"):
                    descriptor = line.split("'")[1]
                    checked = descriptor.startswith(CHECKED) and not descriptor.startswith(NOT_CHECKED)
                    user = descriptor[1:-1].replace("/", ".") if checked else None
                elif user and "|" in line and "const-string" not in line:
                    match = REFERENCE.search(line)
                    if match:
                        owner, member, kind = match.groups()
                        if member:
                            member = member + kind if kind.startswith("(") else member
                        yield user, owner[1:-1], member
            if dump.wait() != 0:
                sys.exit(f"dexdump failed on {name}")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(CONFIG, encoding="utf-8") as config:
        minimum = int(re.search(r"MIN_SDK = (\d+)", config.read()).group(1))
    classes = read_versions(newest("platforms/android-*/data/api-versions.xml"))
    users, problems = set(), {}
    for user, owner, member in references(newest("build-tools/*/dexdump"), sys.argv[1]):
        users.add(user)
        version = classes[owner][0] if member is None and owner in classes else since(classes, owner, member)
        if version is None and owner in HIDDEN_PARENT:
            continue
        if version is None or version > minimum:
            problems.setdefault((owner, member or "", version), set()).add(user)
    if not users:
        sys.exit("No core classes in the APK: were they renamed by R8?")
    for (owner, member, version), where in sorted(problems.items(), key=str):
        needs = f"needs API {version}" if version else "is not in Android"
        print(f"::error::{owner.replace('/', '.')}.{member} {needs}, the app runs from API {minimum} on: {', '.join(sorted(where))}")
    print(f"{len(users)} core classes checked against API {minimum}, {len(problems)} problems")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
