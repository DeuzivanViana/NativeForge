#!/usr/bin/env python3
"""Compiles the app's regular expressions with ICU, the engine Android uses.

The unit tests run on the JVM, whose engine accepts patterns that Android refuses: an unescaped
`}` is a literal there and a PatternSyntaxException on the phone, where it breaks the class that
holds the pattern. Checks every literal passed to `Regex(...)` or `Pattern.compile(...)` in the
main sources; patterns built at run time are not covered.
"""
import ctypes
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CALL = re.compile(r'(?:\bRegex|\bPattern\.compile)\(\s*(?:"""(.*?)"""(?!")|"((?:[^"\\\n]|\\.)*)")', re.S)
ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "b": "\b"}
# What Android's java.util.regex.Pattern always sets: unknown escapes are errors.
UREGEX_ERROR_ON_UNKNOWN_ESCAPES = 512


def load_icu():
    """`uregex_open` of the installed ICU, whose symbols carry the major version."""
    for folder in ("/usr/lib/*-linux-gnu", "/usr/lib64", "/usr/lib"):
        for path in sorted(glob.glob(f"{folder}/libicui18n.so.*")):
            major = path.split(".so.")[1].split(".")[0]
            function = getattr(ctypes.CDLL(path), f"uregex_open_{major}", None)
            if function is not None:
                function.restype = ctypes.c_void_p
                return function
    sys.exit("ICU (libicui18n) is not installed")


def compiles(uregex_open, pattern):
    text = pattern.encode("utf-16-le")
    status = ctypes.c_int(0)
    uregex_open(
        ctypes.c_char_p(text + b"\0\0"), ctypes.c_int(len(text) // 2),
        ctypes.c_uint32(UREGEX_ERROR_ON_UNKNOWN_ESCAPES), None, ctypes.byref(status),
    )
    return status.value <= 0  # Negative values are warnings.


def unescape(literal):
    """The value of a quoted Kotlin or Java string literal."""
    def one(match):
        code = match.group(1)
        return chr(int(code[1:], 16)) if len(code) == 5 else ESCAPES.get(code, code)
    return re.sub(r"\\(u[0-9A-Fa-f]{4}|.)", one, literal)


def main():
    uregex_open = load_icu()
    if compiles(uregex_open, "}") or not compiles(uregex_open, r"\}"):
        sys.exit("This ICU does not behave like Android's; the check would prove nothing")
    files = subprocess.check_output(["git", "-C", ROOT, "ls-files", "*.kt", "*.java"], text=True).splitlines()
    checked, bad = 0, 0
    for name in files:
        if "/src/main/" not in name:
            continue
        with open(os.path.join(ROOT, name), encoding="utf-8") as source:
            text = source.read()
        for match in CALL.finditer(text):
            pattern = match.group(1) if match.group(1) is not None else unescape(match.group(2))
            checked += 1
            if not compiles(uregex_open, pattern):
                bad += 1
                line = text.count("\n", 0, match.start()) + 1
                print(f"{name}:{line}: Android refuses this pattern: {pattern}")
    if not checked:
        sys.exit("No patterns found; the check is broken")
    print(f"{checked} patterns checked, {bad} refused")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
