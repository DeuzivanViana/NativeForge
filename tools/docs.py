#!/usr/bin/env python3
"""Builds the documentation for people and AI assistants who write projects for NativeForge.

    tools/docs.py site OUT    the web pages (docs.html, docs-pt.html), the same guides as one Markdown
                              file each, and llms.txt, next to the pages of tools/licenses.py
    tools/docs.py check       fails when the guides no longer match the code: a key of nativeforge.json,
                              a value, a permission or a library that is missing or does not exist

The text is in site/docs/guide.<language>.md. These lines are replaced by what the repository holds,
so they cannot get old: {{PACKAGES}}, {{TEMPLATES}}, {{BRIDGE}}, {{PROJECT name}} (a folder of
site/docs/examples, compiled by .github/scripts/compile-docs.py), {{VERSION}} and {{MARKDOWN}}.
"""
import html
import json
import re
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SITE = ROOT / "site"
DOCS = SITE / "docs"
PACKAGES = ROOT / "app/bundled-packages"
BRIDGE = ROOT / "packages/android-bridge/include/nf"
CORE = ROOT / "core/project/src/main"
MODEL = CORE / "kotlin/io/nativeforge/core/project/model"
CONFIG = [MODEL / name for name in ("ProjectConfig.kt", "RuntimeKind.kt", "ExportSettings.kt", "AppPermission.kt")]
TEMPLATES = CORE / "kotlin/io/nativeforge/core/project/template/ProjectTemplates.kt"
TEMPLATE_FILES = "core/project/src/main/resources/io/nativeforge/core/project/templates"
REPOSITORY = "https://github.com/DeuzivanViana/NativeForge"
ADDRESS = "https://deuzivanviana.github.io/NativeForge"

# What to #include for each bundled package; "" for the ones that projects do not include.
INCLUDES = {
    "sdl3": "SDL3/SDL.h", "sdl3-image": "SDL3_image/SDL_image.h", "sdl3-ttf": "SDL3_ttf/SDL_ttf.h",
    "sdl3-mixer": "SDL3_mixer/SDL_mixer.h", "sdl2": "SDL.h", "sdl2-image": "SDL_image.h", "sdl2-ttf": "SDL_ttf.h",
    "sdl2-mixer": "SDL_mixer.h", "raylib": "raylib.h", "raygui": "raygui.h", "sfml": "SFML/Graphics.hpp",
    "allegro": "allegro5/allegro.h", "imgui": "imgui.h", "lvgl": "lvgl.h", "slint": "slint_nativeforge.h",
    "native-app-glue": "android_native_app_glue.h", "opengles": "GLES3/gl3.h", "vulkan": "vulkan/vulkan.h",
    "box2d": "box2d/box2d.h", "box3d": "box3d/box3d.h", "lua": "lua.h", "sqlite3": "sqlite3.h", "flecs": "flecs.h",
    "whisper": "whisper.h",
    "ncursesw": "ncurses.h", "mbedtls": "mbedtls/ssl.h", "android-bridge": "nf/android.h", "glm": "glm/glm.hpp",
    "nlohmann-json": "nlohmann/json.hpp", "entt": "entt/entt.hpp", "miniaudio": "miniaudio.h", "stb": "stb_image.h",
    "meson": "", "cython": "", "python-wasi": "",
}

LANGUAGES = {
    "en": {
        "guide": "guide.en.md", "page": "docs.html", "markdown": "nativeforge-docs.md", "lang": "en",
        "title": "NativeForge: creating projects", "tabs": ("Documentation", "License and privacy"), "home": "index.html",
        "other": ("docs-pt.html", "pt-BR", "Português"), "contents": "Contents", "source": "Source code",
        "description": "How to write C and C++ projects for the NativeForge Android IDE, for people and AI assistants.",
        "copy": "Copy everything for an AI", "copied": "Copied", "failed": "Could not copy: open the text file instead",
        "download": "Open as one text file", "copy_code": "Copy",
        "packages": ("Package", "Version", "Include", "Description"), "kinds": {"shared": "shared", "static": "static"},
        "templates": ("Template", "Runtime", "Packages", "Description"),
    },
    "pt": {
        "guide": "guide.pt-BR.md", "page": "docs-pt.html", "markdown": "nativeforge-docs.pt-BR.md", "lang": "pt-BR",
        "title": "NativeForge: criar projetos", "tabs": ("Documentação", "Licença e privacidade"), "home": "pt.html",
        "other": ("docs.html", "en", "English"), "contents": "Conteúdo", "source": "Código-fonte",
        "description": "Como escrever projetos em C e C++ para a IDE para Android NativeForge, para pessoas e IAs.",
        "copy": "Copiar tudo para uma IA", "copied": "Copiado", "failed": "Não foi possível copiar: abra o arquivo de texto",
        "download": "Abrir em um único arquivo de texto", "copy_code": "Copiar",
        "packages": ("Pacote", "Versão", "Inclusão", "Descrição"), "kinds": {"shared": "compartilhada", "static": "estática"},
        "templates": ("Modelo", "Runtime", "Pacotes", "Descrição"),
    },
}

FENCES = {".h": "cpp", ".hpp": "cpp", ".cpp": "cpp", ".c": "c", ".json": "json", ".txt": "cmake"}


# --- What the repository holds ---

def packages() -> list[dict]:
    """Bundled packages that projects can use, one entry per name, in alphabetical order."""
    found = {p["name"]: p for p in json.loads((PACKAGES / "index.json").read_text())["packages"]}
    return [found[name] for name in sorted(found)]


def templates() -> list[dict]:
    """Every template of the New project screen, read from ProjectTemplates.kt."""
    text = TEMPLATES.read_text()
    found = []
    for block in text[text.index("val all:"):text.index("fun byId")].split("SimpleTemplate(")[1:]:
        def field(pattern: str) -> str:
            match = re.search(pattern, block)
            if match is None:
                sys.exit(f"ProjectTemplates.kt: {pattern} not found in a template")
            return match.group(1)
        listed = re.search(r"\bpackages = listOf\(([^)]*)\)", block)
        found.append({
            "id": field(r'\bid = "([^"]+)"'),
            "name": field(r'\bdisplayName = "([^"]+)"'),
            "description": field(r'\bdescription = "([^"]+)"'),
            "runtime": field(r"RuntimeKind\.(\w+)").lower(),
            "packages": re.findall(r'"([^"]+)"', listed.group(1)) if listed else [],
        })
    return found


def version() -> str:
    return re.search(r'versionName = "([^"]+)"', (ROOT / "app/build.gradle.kts").read_text()).group(1)


# --- The guide as Markdown ---

def table(header: tuple, rows: list[list[str]]) -> str:
    lines = [header, ["---"] * len(header), *rows]
    return "\n".join("| " + " | ".join(cell.replace("|", "\\|") for cell in line) + " |" for line in lines)


def package_table(words: dict) -> str:
    rows = []
    for p in packages():
        include = INCLUDES[p["name"]]
        if not include:
            continue
        build = p["build"]
        kind = "shared" if build.get("runtimeLibraries") else "static" if build.get("linkLibraries") else "headers"
        rows.append([f"`{p['name']}`", p["version"], f"`#include <{include}>`", p["description"] + ("" if kind == "headers" else f" ({words['kinds'][kind]})")])
    return table(words["packages"], rows)


def template_table(words: dict) -> str:
    rows = []
    for t in templates():
        folder = f"{TEMPLATE_FILES}/{t['id']}"
        name = f"[`{t['id']}`]({REPOSITORY}/tree/main/{folder})" if (ROOT / folder).is_dir() else f"`{t['id']}`"
        rows.append([name, f"`{t['runtime']}`", ", ".join(f"`{p}`" for p in t["packages"]) or "-", f"{t['name']}. {t['description']}"])
    return table(words["templates"], rows)


def fence(path: str, text: str, language: str) -> str:
    return f"**`{path}`**\n\n```{language}\n{text.rstrip()}\n```"


def project(name: str) -> str:
    """Every file of an example: nativeforge.json first, then build scripts, headers and sources."""
    root = DOCS / "examples" / name
    files = [p for p in root.rglob("*") if p.is_file()]
    if not files:
        sys.exit(f"site/docs/examples/{name} has no files")
    files.sort(key=lambda p: (p.name != "nativeforge.json", p.name != "CMakeLists.txt", p.name.startswith("main."), p.as_posix()))
    return "\n\n".join(fence(p.relative_to(root).as_posix(), p.read_text(), FENCES[p.suffix]) for p in files)


def bridge() -> str:
    headers = sorted(BRIDGE.glob("*.h*"), key=lambda p: (p.name != "types.h", p.name == "jni.h", p.suffix == ".hpp", p.name))
    note = re.compile(r"\A/\* Part of NativeForge.*?\*/\n")
    return "\n\n".join(fence(f"nf/{p.name}", note.sub("", p.read_text()), FENCES[p.suffix]) for p in headers if p.name != "android.h")


def guide(words: dict) -> str:
    text = (DOCS / words["guide"]).read_text()
    text = re.sub(r"^\{\{PROJECT (\w+)\}\}$", lambda m: project(m.group(1)), text, flags=re.MULTILINE)
    for key, value in {"PACKAGES": package_table(words), "TEMPLATES": template_table(words), "BRIDGE": bridge(),
                       "VERSION": version(), "MARKDOWN": f"{ADDRESS}/{words['markdown']}"}.items():
        text = text.replace("{{" + key + "}}", value)
    return text


# --- Markdown to HTML: only what the guides use ---

HEADING = re.compile(r"(#{1,4}) (.+?)(?: \{#([\w-]+)\})?$")


def slug(title: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", title.lower()).strip("-")


def inline(text: str) -> str:
    """Code spans, bold and links. Code is set aside first: nothing inside it is markup."""
    codes: list[str] = []

    def keep(match: re.Match) -> str:
        codes.append(f"<code>{html.escape(match.group(1))}</code>")
        return f"\0{len(codes) - 1}\0"

    text = html.escape(re.sub(r"`([^`]+)`", keep, text), quote=False)
    text = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", text)
    text = re.sub(r"\[([^\]]+)\]\(([^)\s]+)\)", lambda m: f'<a href="{html.escape(m.group(2))}">{m.group(1)}</a>', text)
    return re.sub("\0(\\d+)\0", lambda m: codes[int(m.group(1))], text)


def cells(line: str) -> list[str]:
    return [c.strip().replace("\\|", "|") for c in re.split(r"(?<!\\)\|", line.strip()[1:-1])]


def render(text: str) -> tuple[str, list[tuple[int, str, str]]]:
    """The page's HTML and its headings (level, id, title)."""
    out: list[str] = []
    headings: list[tuple[int, str, str]] = []
    lines = text.split("\n")
    i = 0

    def take(accept) -> list[str]:
        nonlocal i
        start = i
        while i < len(lines) and accept(lines[i]):
            i += 1
        return lines[start:i]

    while i < len(lines):
        line = lines[i]
        if not line.strip():
            i += 1
        elif line.startswith("```"):
            i += 1
            code = take(lambda l: not l.startswith("```"))
            i += 1
            out.append(f'<pre tabindex="0"><code>{html.escape(chr(10).join(code), quote=False)}</code></pre>')
        elif match := HEADING.fullmatch(line):
            level, title, ident = len(match.group(1)), match.group(2), match.group(3) or slug(match.group(2))
            headings.append((level, ident, title))
            out.append(f'<h{level} id="{ident}">{inline(title)}</h{level}>')
            i += 1
        elif line.startswith("|"):
            head, _, *rows = take(lambda l: l.startswith("|"))
            body = "".join("<tr>" + "".join(f"<td>{inline(c)}</td>" for c in cells(r)) + "</tr>" for r in rows)
            titles = "".join(f'<th scope="col">{inline(c)}</th>' for c in cells(head))
            out.append(f'<div class="table" tabindex="0"><table><thead><tr>{titles}</tr></thead><tbody>{body}</tbody></table></div>')
        elif line.startswith("* "):
            out.append("<ul>" + "".join(f"<li>{inline(l[2:])}</li>" for l in take(lambda l: l.startswith("* "))) + "</ul>")
        elif re.match(r"\d+\. ", line):
            items = take(lambda l: re.match(r"\d+\. ", l))
            out.append("<ol>" + "".join(f"<li>{inline(l.split('. ', 1)[1])}</li>" for l in items) + "</ol>")
        else:
            out.append(f"<p>{inline(line)}</p>")
            i += 1
    return "\n".join(out), headings


# --- Output ---

def site(out: Path) -> int:
    if problems := find_problems():
        return report(problems)
    out.mkdir(parents=True, exist_ok=True)
    template = (DOCS / "page.html").read_text()
    for words in LANGUAGES.values():
        text = guide(words)
        # The heading ids are this page's own notation; other readers would show them.
        (out / words["markdown"]).write_text(re.sub(r"^(#+ .+?) \{#[\w-]+\}$", r"\1", text, flags=re.MULTILINE))
        body, headings = render(text)
        title_end = body.index("</h1>") + len("</h1>")
        contents = "".join(f'<li><a href="#{ident}">{inline(title)}</a></li>' for level, ident, title in headings if level == 2)
        other, other_lang, other_name = words["other"]
        page = template
        for key, value in {
            "LANG": words["lang"], "TITLE": words["title"], "DESCRIPTION": words["description"], "TAB_DOCS": words["tabs"][0],
            "TAB_LEGAL": words["tabs"][1], "PAGE": words["page"], "HOME": words["home"], "OTHER": other, "OTHER_LANG": other_lang,
            "OTHER_NAME": other_name, "CONTENTS_TITLE": words["contents"], "COPY": words["copy"], "COPIED": words["copied"],
            "FAILED": words["failed"], "DOWNLOAD": words["download"], "COPY_CODE": words["copy_code"], "MARKDOWN": words["markdown"],
            "REPOSITORY": REPOSITORY, "SOURCE": words["source"], "CONTENTS": contents, "HEADING": body[:title_end], "BODY": body[title_end:],
        }.items():
            page = page.replace("{{" + key + "}}", value)
        (out / words["page"]).write_text(page)
    (out / "docs.css").write_text((DOCS / "docs.css").read_text())
    en, pt = LANGUAGES["en"], LANGUAGES["pt"]
    (out / "llms.txt").write_text(
        "# NativeForge\n\n"
        "> Android IDE that compiles C and C++ on the phone, runs console and graphical programs, and exports them as APK, AAB or web page.\n\n"
        "## Documentation\n\n"
        f"- [{en['title']}]({ADDRESS}/{en['markdown']}): everything needed to write a project: nativeforge.json, runtimes, libraries, "
        "files, permissions, complete examples and the Android API reference\n"
        f"- [{pt['title']}]({ADDRESS}/{pt['markdown']}): the same guide in Brazilian Portuguese\n"
    )
    print(f"Wrote the documentation to {out}")
    return 0


# --- Check against the code ---

def config_facts() -> tuple[dict[str, set[str]], dict[str, set[str]], set[str]]:
    """Keys of nativeforge.json by class, values of the enum keys, and the permissions the app offers."""
    text = "\n".join(file.read_text() for file in CONFIG)

    def constructor(name: str) -> str:
        return re.search(rf"data class {name}\((.*?)\n\)", text, re.DOTALL).group(1)

    keys = {name: set(re.findall(r"^    val (\w+):", constructor(name), re.MULTILINE)) for name in ("ProjectConfig", "ExportSettings")}
    enums = {m.group(1): set(re.findall(r'@SerialName\("([^"]+)"\)', m.group(2)))
             for m in re.finditer(r"enum class (\w+)[^{]*\{(.*?)\n( {4})?\}", text, re.DOTALL)}
    values = {}
    for name in keys:
        for key, kind in re.findall(r"^    val (\w+): (\w+)", constructor(name), re.MULTILINE):
            if enums.get(kind):
                values[key] = enums[kind]
    offered = text[text.index("enum class AppPermission"):text.index("fun isIn")]
    constants = dict(re.findall(r'const val (\w+) = "([^"]+)"', text))
    permissions = set(re.findall(r'"(android\.permission\.\w+)"', offered)) | {v for k, v in constants.items() if k in offered}
    return keys, values, permissions


def json_problems(where: str, text: str, keys: dict, values: dict, names: set[str]) -> list[str]:
    try:
        config = json.loads(text)
    except json.JSONDecodeError as error:
        return [f"{where}: {error}"]
    export = config.get("export", {})
    problems = [f"{where}: unknown key {k}" for k in [*(config.keys() - keys["ProjectConfig"]), *(export.keys() - keys["ExportSettings"])]]
    problems += [f"{where}: {k} cannot be {v}" for k, v in [*config.items(), *export.items()] if k in values and v not in values[k]]
    problems += [f"{where}: no bundled package {p}" for p in config.get("packages", []) if p not in names]
    if "export" in config:
        problems += [f"{where}: export needs {k}" for k in ("appName", "packageId") if k not in export]
    return problems + ([] if "name" in config else [f"{where}: no name"])


def find_problems() -> list[str]:
    keys, values, permissions = config_facts()
    if len(keys["ProjectConfig"]) < 20 or len(permissions) < 15 or not {"runtime", "buildSystem", "orientation"} <= values.keys():
        return ["The files of nativeforge.json's model changed shape: update config_facts() in tools/docs.py"]
    names = {p["name"] for p in packages()}
    problems = [f"package {n} needs a line in INCLUDES of tools/docs.py" for n in sorted(names - INCLUDES.keys())]
    problems += [f"INCLUDES of tools/docs.py names {n}, which is not bundled" for n in sorted(INCLUDES.keys() - names)]
    for p in packages():
        include = INCLUDES.get(p["name"])
        if include:
            with tarfile.open(PACKAGES / p["downloadUrl"].removeprefix("asset:packages/")) as tar:
                files = {Path(n).as_posix() for n in tar.getnames()}
            if not any(f"{folder}/{include}" in files for folder in p["build"]["includeDirs"]):
                problems.append(f"package {p['name']} has no {include}")
    if problems:
        return problems
    anchors = {}
    for words in LANGUAGES.values():
        where = words["guide"]
        source, text = (DOCS / where).read_text(), guide(words)
        rows = set(re.findall(r"`([^`]+)`", " ".join(l.split("|")[1] for l in source.split("\n") if l.startswith("| `"))))
        problems += [f"{where}: {k} of nativeforge.json is not in a table" for k in sorted(set().union(*keys.values()) - rows)]
        for key, allowed in values.items():
            line = next((l for l in source.split("\n") if re.match(rf"\| `{key}`", l)), "")
            problems += [f"{where}: {key} does not list {v}" for v in sorted(allowed) if f"`{v}`" not in line]
        problems += [f"{where}: {p} is not in the permissions table" for p in sorted(permissions) if f"`{p}`" not in source]
        for block in re.findall(r"^```json\n(.*?)^```", text, re.DOTALL | re.MULTILINE):
            problems += json_problems(where, block, keys, values, names)
        problems += [f"{where}: {t} was not replaced" for t in re.findall(r"\{\{\w[^}]*\}\}", text)]
        body, headings = render(text)
        idents = [ident for _, ident, _ in headings]
        problems += [f"{where}: two headings are #{i}" for i in sorted({i for i in idents if idents.count(i) > 1})]
        problems += [f"{where}: no heading is #{a}" for a in sorted(set(re.findall(r'href="#([^"]+)"', body)) - set(idents))]
        anchors[where] = idents
    first, second = anchors.items()
    problems += [f"#{i} is not a heading of both guides" for i in sorted(set(first[1]) ^ set(second[1]))]
    return problems


def report(problems: list[str]) -> int:
    for problem in problems:
        print(f"::error::{problem}")
    if not problems:
        print("The documentation matches the code.")
    return 1 if problems else 0


def main(arguments: list[str]) -> int:
    match arguments:
        case ["site", out]:
            return site(Path(out))
        case ["check"]:
            return report(find_problems())
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
