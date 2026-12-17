#!/usr/bin/env python3
"""Rewrites TextMate grammar regexes that Joni (the Java regex engine sora-editor uses
on Android) rejects, keeping their meaning.

VS Code's grammars target Oniguruma 6.9, which accepts variable-length look-behinds
and `x+{1,0}`. Joni does not; tm4e then drops the rule, and when the dropped pattern
is the `end` of a comment, the comment never ends and the rest of the file is shown
as a comment. Run this after updating a grammar from upstream:

    tools/textmate-joni-compat.py feature/editor/src/main/assets/textmate/grammars/*.json

GrammarJoniTest checks that every pattern compiles.
"""
import json
import re
import sys

KEYS = {"match", "begin", "end", "while"}

LITERALS = [
    # Optional possessive whitespace, written as Oniguruma's reversed interval.
    (r"\s+{1,0}", r"\s*+"),
    # End of a line that is not continued with a backslash.
    (r"(?<=(?:^|[^\\])\n)", r"(?<=[^\\]\n|^\n)"),
    (r"(?<=(?:\W|^)for ?\()", r"(?<=\Wfor\(|\Wfor \(|^for\(|^for \()"),
    (r"(?<=\.\*?|->\*??)", r"(?<=\.|\.\*|->|->\*)"),
    # Markdown strikethrough: a back-reference (any number of ~) inside a look-behind.
    (r"(?!(?<=_\1)\w)", r"(?!(?<=_~~)\w)"),
    # HLSL semantics after `:` or `: `.
    (r"(?<=:\s?)", r"(?<=:|:\s)"),
    # Rust paths: `::` not after super or self.
    (r"((?<!s(?:uper|elf))::)", r"((?<!super|self)::)"),
    # JavaScript `using` declarations: `\s+` cannot be in a look-behind, so `await using`
    # is recognized with one whitespace character between the words.
    (
        r"(?<!(?:^|[^$._[:alnum:]]|^await\s+|[^$._[:alnum:]]await\s+)using)",
        r"(?<!^using|[^$._[:alnum:]]using|^await\susing|[^$._[:alnum:]]await\susing)",
    ),
]

# (?<=(?:^until| until|\tuntil) ) in the shell grammar: the shared suffix is moved into
# every alternative so they sit at the top level of the look-behind.
GROUP_THEN_SUFFIX = re.compile(r"\(\?<=\(\?:((?:[^()|\[\]]+\|)+[^()|\[\]]+)\)([^()|\[\]]+)\)")


def distribute(m: re.Match) -> str:
    return "(?<=" + "|".join(alt + m.group(2) for alt in m.group(1).split("|")) + ")"


# (?<!(?:\W|^)(?:a|bc)) and (?<=(?:\W|^)word): alternatives of different lengths
# are only allowed at the top level of a look-behind.
WORD_LIST = re.compile(r"\(\?<([=!])\(\?:\\W\|\^\)(?:\(\?:([A-Za-z0-9_|]+)\)|([A-Za-z0-9_]+))\)")


def expand(m: re.Match) -> str:
    words = (m.group(2) or m.group(3)).split("|")
    alternatives = [f"\\W{w}" for w in words] + [f"^{w}" for w in words]
    return f"(?<{m.group(1)}" + "|".join(alternatives) + ")"


# (?<!(?:^|[^$._[:alnum:]])import) in the JavaScript grammar: same as WORD_LIST with
# another "not part of a name" class.
JS_WORD = re.compile(r"\(\?<([=!])\(\?:\^\|\[\^\$\._\[:alnum:\]\]\)([A-Za-z]+)\)")


def expand_js(m: re.Match) -> str:
    return f"(?<{m.group(1)}^{m.group(2)}|[^$._[:alnum:]]{m.group(2)})"


# CSS selectors: (?<=^|(^|[^:])\s|[;{}]|\*/|\\(?:\h{1,6}|.)) has a nested group of two lengths
# and a CSS escape of 1 to 6 hex digits. The alternatives are spelled out; the empty group
# in front keeps the numbers of the capture groups that follow.
CSS_SELECTOR_START = re.compile(
    r"\(\?<=\^\|\(\^\|\[\^:\]\)\\s\|(\[[^\]]*\])\|\\\*/\|\\\\\(\?:\\h\{1,6\}\|\.\)\)"
)


def expand_css(m: re.Match) -> str:
    escapes = "|".join("\\\\" + "\\h" * n for n in range(1, 7))
    return rf"()(?<=^|^\s|[^:]\s|{m.group(1)}|\*/|{escapes}|\\.)"


def fix(pattern: str) -> str:
    for old, new in LITERALS:
        pattern = pattern.replace(old, new)
    pattern = GROUP_THEN_SUFFIX.sub(distribute, pattern)
    pattern = JS_WORD.sub(expand_js, pattern)
    pattern = CSS_SELECTOR_START.sub(expand_css, pattern)
    return WORD_LIST.sub(expand, pattern)


def walk(node, counter):
    if isinstance(node, dict):
        for key, value in node.items():
            if key in KEYS and isinstance(value, str):
                fixed = fix(value)
                if fixed != value:
                    node[key] = fixed
                    counter[0] += 1
            else:
                walk(value, counter)
    elif isinstance(node, list):
        for item in node:
            walk(item, counter)


for path in sys.argv[1:]:
    with open(path, encoding="utf-8") as f:
        grammar = json.load(f)
    counter = [0]
    walk(grammar, counter)
    if counter[0]:
        with open(path, "w", encoding="utf-8") as f:
            json.dump(grammar, f, ensure_ascii=False, separators=(",", ":"))
    print(f"{path}: {counter[0]} patterns rewritten")
