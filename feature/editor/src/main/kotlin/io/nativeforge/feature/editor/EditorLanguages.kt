package io.nativeforge.feature.editor

import io.nativeforge.core.common.text.IndentRules

/** Maps file names to TextMate scope names registered in `assets/textmate/languages.json`. */
object EditorLanguages {
    private const val C = "source.c"
    private const val CPP = "source.cpp"
    private const val CMAKE = "source.cmake"
    private const val JSON = "source.json"
    private const val JSONC = "source.json.comments"
    private const val YAML = "source.yaml"
    private const val TOML = "source.toml"
    private const val INI = "source.ini"
    private const val MAKE = "source.makefile"
    private const val SHELL = "source.shell"
    private const val PYTHON = "source.python"
    private const val MARKDOWN = "text.html.markdown"
    private const val XML = "text.xml"
    private const val GLSL = "source.glsl"
    private const val DIFF = "source.diff"
    private const val LUA = "source.lua"
    private const val MESON = "source.meson"
    private const val NINJA = "source.ninja"
    private const val ASM = "source.asm.x86_64"
    private const val LLVM = "source.llvm"
    private const val JAVA = "source.java"
    private const val KOTLIN = "source.kotlin"
    private const val JS = "source.js"
    private const val HTML = "text.html.basic"
    private const val CSS = "source.css"
    private const val DOCKER = "source.dockerfile"
    private const val RUST = "source.rust"
    private const val ZIG = "source.zig"
    private const val HLSL = "source.hlsl"
    private const val WGSL = "source.wgsl"
    private const val SQL = "source.sql"
    private const val PROTO = "source.proto"
    private const val BATCH = "source.batchfile"

    private val BY_EXTENSION = mapOf(
        "c" to C,
        "h" to CPP,
        "cpp" to CPP, "cc" to CPP, "cxx" to CPP, "c++" to CPP,
        "hpp" to CPP, "hh" to CPP, "hxx" to CPP, "inl" to CPP, "ipp" to CPP, "tpp" to CPP,
        "cmake" to CMAKE,
        "json" to JSON,
        "jsonc" to JSONC, "json5" to JSONC,
        "yml" to YAML, "yaml" to YAML,
        "toml" to TOML,
        "ini" to INI, "cfg" to INI, "conf" to INI, "properties" to INI, "editorconfig" to INI, "gitconfig" to INI,
        "mk" to MAKE, "mak" to MAKE, "make" to MAKE,
        "sh" to SHELL, "bash" to SHELL, "zsh" to SHELL, "ksh" to SHELL,
        // Cython (.pyx, .pxd, .pxi) is a superset of Python; the Python grammar covers most of it.
        "py" to PYTHON, "pyw" to PYTHON, "pyx" to PYTHON, "pxd" to PYTHON, "pxi" to PYTHON,
        "md" to MARKDOWN, "markdown" to MARKDOWN,
        "xml" to XML, "svg" to XML, "plist" to XML, "xsd" to XML, "tmx" to XML,
        "glsl" to GLSL, "vert" to GLSL, "frag" to GLSL, "geom" to GLSL, "comp" to GLSL,
        "tesc" to GLSL, "tese" to GLSL, "vsh" to GLSL, "fsh" to GLSL,
        "diff" to DIFF, "patch" to DIFF,
        "lua" to LUA, "rockspec" to LUA,
        "ninja" to NINJA,
        // GNU as for any architecture: the grammar is x86-64's, with ARM's // comments added.
        "s" to ASM, "asm" to ASM, "nasm" to ASM,
        "ll" to LLVM,
        "java" to JAVA,
        "kt" to KOTLIN, "kts" to KOTLIN,
        "js" to JS, "mjs" to JS, "cjs" to JS,
        "html" to HTML, "htm" to HTML,
        "css" to CSS,
        "dockerfile" to DOCKER,
        "rs" to RUST,
        "zig" to ZIG, "zon" to ZIG,
        "hlsl" to HLSL, "hlsli" to HLSL, "fx" to HLSL,
        "wgsl" to WGSL,
        "sql" to SQL,
        "proto" to PROTO,
        "bat" to BATCH, "cmd" to BATCH,
    )

    /** Whole file names, and dotfiles whose name is not an extension. */
    private val BY_NAME = mapOf(
        "CMakeLists.txt" to CMAKE,
        "Makefile" to MAKE, "makefile" to MAKE, "GNUmakefile" to MAKE,
        // clang-format, clangd and clang-tidy read YAML.
        ".clang-format" to YAML, "_clang-format" to YAML, ".clangd" to YAML, ".clang-tidy" to YAML,
        ".editorconfig" to INI, ".gitconfig" to INI, ".gitmodules" to INI,
        ".bashrc" to SHELL, ".profile" to SHELL, ".bash_profile" to SHELL, ".zshrc" to SHELL,
        "configure" to SHELL, "gradlew" to SHELL,
        "meson.build" to MESON, "meson_options.txt" to MESON, "meson.options" to MESON,
        "Dockerfile" to DOCKER, "Containerfile" to DOCKER,
        "gradlew.bat" to BATCH,
    )

    /**
     * Line comment of each language with one; the others ([JSON], [XML], [MARKDOWN], [DIFF],
     * [HTML], [CSS]) have none. Assembly gets `//`: `.S` files go through the C preprocessor,
     * which removes it on every architecture, and AArch64's assembler reads it in `.s` files.
     */
    private val LINE_COMMENTS = mapOf(
        C to "//", CPP to "//", GLSL to "//", JSONC to "//", ASM to "//", JAVA to "//", KOTLIN to "//",
        JS to "//", RUST to "//", ZIG to "//", HLSL to "//", WGSL to "//", PROTO to "//",
        CMAKE to "#", YAML to "#", TOML to "#", INI to "#", MAKE to "#", SHELL to "#", PYTHON to "#",
        MESON to "#", NINJA to "#", DOCKER to "#",
        LUA to "--", SQL to "--",
        LLVM to ";",
        BATCH to "REM ",
    )

    private val C_LIKE = setOf(C, CPP, GLSL, HLSL, WGSL, JAVA, KOTLIN, JS, RUST, ZIG, PROTO, CSS)

    /** Every scope [scopeFor] can return. */
    val scopes: Set<String> get() = (BY_EXTENSION.values + BY_NAME.values + CMAKE).toSet()

    /** Returns the scope for [fileName], or null for plain text. */
    fun scopeFor(fileName: String): String? {
        val name = fileName.substringAfterLast('/')
        BY_NAME[name]?.let { return it }
        val lower = name.lowercase()
        // CMake's configure_file() templates: config.cmake.in, FooConfig.cmake.in.
        if (lower.endsWith(".cmake.in")) return CMAKE
        // Dockerfile.android, Dockerfile.release...
        if (lower.startsWith("dockerfile.") || lower.startsWith("containerfile.")) return DOCKER
        return BY_EXTENSION[lower.substringAfterLast('.', "")]
    }

    /**
     * What Enter indents in [fileName]; null where the grammar's own rules know better (Lua's
     * `then ... end`) or there is nothing to go by (plain text, Markdown).
     */
    fun indentRules(fileName: String): IndentRules? = when (scopeFor(fileName)) {
        in C_LIKE -> IndentRules.C_LIKE
        PYTHON -> IndentRules.PYTHON
        MAKE -> IndentRules.MAKE
        JSON, JSONC, CMAKE, TOML, MESON, SHELL -> IndentRules.BRACKETS
        else -> null
    }

    /** Makefiles need tabs: make rejects a recipe line that starts with spaces. */
    fun requiresTabs(fileName: String): Boolean = scopeFor(fileName) == MAKE

    /**
     * Prefix that comments out a line of [fileName]: `#` in CMake, Makefiles, shell, YAML...,
     * `//` in C-like languages and plain text, and null where the language has no line comment.
     */
    fun lineComment(fileName: String): String? {
        val scope = scopeFor(fileName) ?: return "//"
        return LINE_COMMENTS[scope]
    }
}
