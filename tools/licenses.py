#!/usr/bin/env python3
"""Keeps NativeForge's license list complete and writes everything made from it.

The list is app/src/main/assets/legal/components.json, edited by hand; the license texts are in
legal/texts/. The app shows both in Settings > About > Licenses, and exports take their notices
from them. This script does the rest:

    tools/licenses.py update            texts of the bundled libraries (from their archives) and
                                        THIRD_PARTY_NOTICES.md; run it after changing the list
                                        or rebuilding app/bundled-packages
    tools/licenses.py check [DEPS...]   fails when `update` would change something, a text is
                                        missing or unused, or a bundled library has no entry.
                                        DEPS are outputs of `./gradlew :app:dependencies`: every
                                        library in them needs an entry whose "maven" matches it
    tools/licenses.py site OUT          the legal web page (GitHub Pages), from site/ and the list

Fields of a component: group, name, license (SPDX ids where they exist), url, texts, and
optionally version, description, package (name in bundled-packages; gives version and texts),
maven (patterns of the Gradle libraries it covers), exports ("app", "web": part of every such
export) and copyleft (its license can set terms for the whole exported app).
"""
import fnmatch
import hashlib
import html
import json
import re
import shutil
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LEGAL = ROOT / "app/src/main/assets/legal"
COMPONENTS = LEGAL / "components.json"
TEXTS = LEGAL / "texts"
PACKAGES = ROOT / "app/bundled-packages"
NOTICES = ROOT / "THIRD_PARTY_NOTICES.md"
SITE = ROOT / "site"
REPOSITORY = "https://github.com/DeuzivanViana/NativeForge"

# Copies in legal/texts/ of files the repository keeps at its root.
COPIES = {"gpl-3.0.txt": "LICENSE", "nativeforge-runtime.txt": "LICENSE.runtime", "nativeforge-exception.txt": "LICENSE.exception"}

GROUPS = {
    "app": "The app",
    "editor": "Syntax highlighting and themes",
    "web": "Remote web IDE",
    "library": "Libraries for your programs",
    "toolchain": "Downloaded when you ask for it",
}

# These two archives carry the notices of the whole NDK (500 KB); the list names the ones that
# apply to their headers instead.
OWN_TEXTS = {"opengles", "vulkan"}


def bundled_index() -> dict:
    """Bundled packages by name. Every architecture has the same version."""
    packages = json.loads((PACKAGES / "index.json").read_text())["packages"]
    return {p["name"]: p for p in packages}


def license_files(package: dict) -> dict[str, str]:
    """Texts in the archive's share/licenses/, by file name, without repeated ones."""
    archive = PACKAGES / package["downloadUrl"].removeprefix("asset:packages/")
    texts: dict[str, str] = {}
    seen = set()
    with tarfile.open(archive) as tar:
        for member in sorted(tar.getmembers(), key=lambda m: m.name):
            if not member.isfile() or "share/licenses/" not in member.name:
                continue
            text = clean(tar.extractfile(member).read().decode("utf-8", "replace"))
            digest = hashlib.sha256(text.encode()).hexdigest()
            if digest not in seen:
                seen.add(digest)
                texts[Path(member.name).name] = text
    return texts


def clean(text: str) -> str:
    lines = text.replace("\r\n", "\n").replace("\f", "\n").split("\n")
    return "\n".join(line.rstrip() for line in lines).strip("\n") + "\n"


def generate() -> tuple[dict[Path, str], list[str]]:
    """Every file this script owns with its contents, and the problems found on the way."""
    data = json.loads(COMPONENTS.read_text())
    index = bundled_index()
    files: dict[Path, str] = {}
    problems = []
    for component in data["components"]:
        name = component.get("package")
        if not name:
            continue
        if name not in index:
            problems.append(f"{component['name']}: no bundled package is called {name}")
            continue
        component["version"] = index[name]["version"]
        if name in OWN_TEXTS:
            continue
        texts = license_files(index[name])
        if not texts:
            problems.append(f"{name}: its archive has no share/licenses/")
        component["texts"] = []
        for file, text in texts.items():
            path = f"packages/{name}-{file}"
            files[TEXTS / path] = text
            component["texts"].append(path)
    listed = {c.get("package") for c in data["components"]}
    problems += [f"bundled package {name} is not in components.json" for name in index if name not in listed]
    for copy, source in COPIES.items():
        files[TEXTS / copy] = (ROOT / source).read_text()
    files[COMPONENTS] = json.dumps(data, indent=2, ensure_ascii=False) + "\n"
    files[NOTICES] = notices(data["components"])
    return files, problems


def notices(components: list[dict]) -> str:
    out = [
        "# Third-party notices",
        "",
        "NativeForge itself is under the GNU General Public License, version 3 or later ([LICENSE](LICENSE)),",
        "with an additional permission for the EPL-2.0 libraries below ([LICENSE.exception](LICENSE.exception))",
        "and an exception for the files it copies into exported programs ([LICENSE.runtime](LICENSE.runtime)).",
        "",
        "This file is written by `tools/licenses.py update` from",
        "[components.json](app/src/main/assets/legal/components.json); edit that one. The license texts are in",
        "[app/src/main/assets/legal/texts](app/src/main/assets/legal/texts), and the app shows them in",
        "Settings > About > Licenses.",
    ]
    for group, title in GROUPS.items():
        out += ["", f"## {title}", "", "| Component | License | Notes |", "| --- | --- | --- |"]
        for c in (c for c in components if c["group"] == group):
            version = f" {c['version']}" if c.get("version") else ""
            out.append(f"| [{c['name']}]({c['url']}){version} | {c['license']} | {c.get('description', '').replace('|', chr(92) + '|')} |")
    out += [
        "",
        "The libraries for your programs are in `app/bundled-packages/`, built from each project's sources by",
        "`packages/build-android-libs.sh`; each archive also has its license files under `share/licenses/`.",
        "",
    ]
    return "\n".join(out)


def stale_texts(files: dict[Path, str]) -> list[Path]:
    """Texts under packages/ that no archive has any more."""
    return [p for p in (TEXTS / "packages").glob("*") if p not in files]


def update() -> int:
    files, problems = generate()
    for path, text in files.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    for path in stale_texts(files):
        path.unlink()
    return report(problems + list_problems())


def list_problems() -> list[str]:
    components = json.loads(COMPONENTS.read_text())["components"]
    problems = []
    used = {"gpl-3.0.txt", "nativeforge-exception.txt"}
    for c in components:
        if c["group"] not in GROUPS:
            problems.append(f"{c['name']}: unknown group {c['group']}")
        if not c["texts"] and c["license"] != "Per package":
            problems.append(f"{c['name']}: no license text")
        for text in c["texts"]:
            used.add(text)
            if not (TEXTS / text).is_file():
                problems.append(f"{c['name']}: {text} does not exist")
    for path in TEXTS.rglob("*"):
        if path.is_file() and path.relative_to(TEXTS).as_posix() not in used:
            problems.append(f"legal/texts/{path.relative_to(TEXTS).as_posix()} is not used")
    return problems


def dependency_problems(reports: list[str]) -> list[str]:
    components = json.loads(COMPONENTS.read_text())["components"]
    patterns = [p for c in components for p in c.get("maven", [])]
    libraries = set()
    for report_file in reports:
        found = set(re.findall(r"--- ([\w.-]+:[\w.-]+)[: ]", Path(report_file).read_text()))
        if not found:
            return [f"{report_file} lists no libraries"]
        libraries |= found
    return [f"{lib} has no entry in components.json" for lib in sorted(libraries) if not any(fnmatch.fnmatchcase(lib, p) for p in patterns)]


def check(reports: list[str]) -> int:
    files, problems = generate()
    for path, text in files.items():
        if not path.is_file() or path.read_text() != text:
            problems.append(f"{path.relative_to(ROOT)} is out of date: run tools/licenses.py update")
    problems += [f"{p.relative_to(ROOT)} is out of date: run tools/licenses.py update" for p in stale_texts(files)]
    return report(problems + list_problems() + dependency_problems(reports))


def report(problems: list[str]) -> int:
    for problem in problems:
        print(f"::error::{problem}")
    if not problems:
        print("The license list is complete.")
    return 1 if problems else 0


# --- Web page ---

def markdown(text: str) -> str:
    """The little Markdown the privacy text uses: headings, paragraphs and `-` lists."""
    out = []
    for block in re.split(r"\n\s*\n", text.strip()):
        lines = block.split("\n")
        if lines[0].startswith("#"):
            level = len(lines[0]) - len(lines[0].lstrip("#"))
            out.append(f"<h{level + 1}>{inline(lines[0].lstrip('# '))}</h{level + 1}>")
        elif lines[0].startswith("- "):
            items = re.split(r"\n- ", block[2:])
            out.append("<ul>" + "".join(f"<li>{inline(' '.join(i.split()))}</li>" for i in items) + "</ul>")
        else:
            out.append(f"<p>{inline(' '.join(lines))}</p>")
    return "\n".join(out)


def inline(text: str) -> str:
    return re.sub(r"(https://[^\s<]*[^\s<.,)])", r'<a href="\1">\1</a>', html.escape(text))


def page_text(text: str) -> str:
    """Address of a text on the page: always .txt, so browsers show it instead of downloading it."""
    name = text.replace("/", "-")
    return f"texts/{name if name.endswith('.txt') else name + '.txt'}"


def site(out: Path) -> int:
    components = json.loads(COMPONENTS.read_text())["components"]
    out.mkdir(parents=True, exist_ok=True)
    for path in TEXTS.rglob("*"):
        if path.is_file():
            target = out / page_text(path.relative_to(TEXTS).as_posix())
            target.parent.mkdir(exist_ok=True)
            shutil.copy(path, target)
    shutil.copy(SITE / "style.css", out / "style.css")
    pages = {
        "index.html": ("index.html", LEGAL / "privacy.md", "License text", GROUPS),
        "pt.html": ("pt.html", SITE / "privacy.pt-BR.md", "Texto da licença", {
            "app": "O aplicativo",
            "editor": "Realce de sintaxe e temas",
            "web": "IDE web remota",
            "library": "Bibliotecas para os seus programas",
            "toolchain": "Baixado quando você pede",
        }),
    }
    for page, (template, privacy, label, groups) in pages.items():
        sections = []
        for group, title in groups.items():
            rows = []
            for c in (c for c in components if c["group"] == group):
                texts = "".join(f'<li><a href="{html.escape(page_text(t))}">{html.escape(Path(t).name)}</a></li>' for t in c["texts"])
                version = f" {html.escape(c['version'])}" if c.get("version") else ""
                rows.append(
                    f"<details><summary><span>{html.escape(c['name'])}{version}</span> <small>{html.escape(c['license'])}</small></summary>"
                    + (f"<p lang=\"en\">{html.escape(c['description'])}</p>" if c.get("description") else "")
                    + f'<p><a href="{html.escape(c["url"])}">{html.escape(c["url"])}</a></p>'
                    + (f"<p>{label}:</p><ul>{texts}</ul>" if texts else "")
                    + "</details>"
                )
            sections.append(f"<h3>{html.escape(title)}</h3>\n" + "\n".join(rows))
        text = (SITE / template).read_text()
        for key, value in {"{{PRIVACY}}": markdown(privacy.read_text()), "{{COMPONENTS}}": "\n".join(sections), "{{REPOSITORY}}": REPOSITORY}.items():
            text = text.replace(key, value)
        (out / page).write_text(text)
    print(f"Wrote the page to {out}")
    return 0


def main(arguments: list[str]) -> int:
    match arguments:
        case ["update"]:
            return update()
        case ["check", *reports]:
            return check(reports)
        case ["site", out]:
            return site(Path(out))
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
