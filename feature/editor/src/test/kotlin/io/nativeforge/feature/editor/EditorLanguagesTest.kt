package io.nativeforge.feature.editor

import com.google.gson.JsonParser
import java.io.File
import io.nativeforge.core.common.text.Indent
import io.nativeforge.core.common.text.IndentRules
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class EditorLanguagesTest {
    private val assets = File("src/main/assets")

    @Test
    fun filesOfCAndCppProjectsGetTheirLanguage() {
        val expected = mapOf(
            "main.c" to "source.c",
            "src/game.hpp" to "source.cpp",
            "CMakeLists.txt" to "source.cmake",
            "cmake/FindFoo.cmake" to "source.cmake",
            "config.h.cmake.in" to "source.cmake",
            "nativeforge.json" to "source.json",
            "CMakePresets.json" to "source.json",
            ".clang-format" to "source.yaml",
            ".clangd" to "source.yaml",
            "ci.yml" to "source.yaml",
            "Cargo.toml" to "source.toml",
            ".editorconfig" to "source.ini",
            "Makefile" to "source.makefile",
            "rules.mk" to "source.makefile",
            "build.sh" to "source.shell",
            "tools/gen.py" to "source.python",
            "README.md" to "text.html.markdown",
            "AndroidManifest.xml" to "text.xml",
            "shaders/light.frag" to "source.glsl",
            "fix.patch" to "source.diff",
            // Languages that often live next to C and C++ code.
            "scripts/init.lua" to "source.lua",
            "meson.build" to "source.meson",
            "sub/meson.build" to "source.meson",
            "meson_options.txt" to "source.meson",
            "meson.options" to "source.meson",
            "build.ninja" to "source.ninja",
            "rules.ninja" to "source.ninja",
            "start.S" to "source.asm.x86_64",
            "memcpy.s" to "source.asm.x86_64",
            "boot.asm" to "source.asm.x86_64",
            "kernel.ll" to "source.llvm",
            "MainActivity.java" to "source.java",
            "Bridge.kt" to "source.kotlin",
            "build.gradle.kts" to "source.kotlin",
            "web/shell.js" to "source.js",
            "web/glue.mjs" to "source.js",
            "web/index.html" to "text.html.basic",
            "web/style.css" to "source.css",
            "Dockerfile" to "source.dockerfile",
            "Dockerfile.android" to "source.dockerfile",
            "Containerfile" to "source.dockerfile",
            "src/lib.rs" to "source.rust",
            "build.zig" to "source.zig",
            "build.zig.zon" to "source.zig",
            "shaders/blur.hlsl" to "source.hlsl",
            "shaders/sky.wgsl" to "source.wgsl",
            "schema.sql" to "source.sql",
            "msg.proto" to "source.proto",
            "build.bat" to "source.batchfile",
            "fast.pyx" to "source.python",
            "fast.pxd" to "source.python",
        )
        expected.forEach { (file, scope) -> assertEquals(scope, EditorLanguages.scopeFor(file), file) }
        assertNull(EditorLanguages.scopeFor("notes.txt"))
    }

    @Test
    fun lineCommentsFollowTheLanguage() {
        assertEquals("#", EditorLanguages.lineComment("CMakeLists.txt"))
        assertEquals("#", EditorLanguages.lineComment("Makefile"))
        assertEquals("#", EditorLanguages.lineComment(".clang-format"))
        assertEquals("//", EditorLanguages.lineComment("main.cpp"))
        assertEquals("//", EditorLanguages.lineComment("light.frag"))
        assertEquals("//", EditorLanguages.lineComment("notes.txt"))
        assertNull(EditorLanguages.lineComment("nativeforge.json"))
        assertNull(EditorLanguages.lineComment("README.md"))
        assertEquals("--", EditorLanguages.lineComment("init.lua"))
        assertEquals("--", EditorLanguages.lineComment("schema.sql"))
        assertEquals("#", EditorLanguages.lineComment("meson.build"))
        assertEquals("#", EditorLanguages.lineComment("build.ninja"))
        assertEquals("#", EditorLanguages.lineComment("Dockerfile"))
        assertEquals("#", EditorLanguages.lineComment("fast.pyx"))
        // .S files go through the C preprocessor, so // works on every architecture.
        assertEquals("//", EditorLanguages.lineComment("start.S"))
        assertEquals(";", EditorLanguages.lineComment("kernel.ll"))
        assertEquals("//", EditorLanguages.lineComment("lib.rs"))
        assertEquals("//", EditorLanguages.lineComment("Bridge.kt"))
        assertEquals("REM ", EditorLanguages.lineComment("build.bat"))
        assertNull(EditorLanguages.lineComment("index.html"))
        assertNull(EditorLanguages.lineComment("style.css"))
    }

    @Test
    fun everyScopeIsRegisteredWithExistingFiles() {
        val languages = JsonParser.parseString(File(assets, "textmate/languages.json").readText())
            .asJsonObject.getAsJsonArray("languages").map { it.asJsonObject }
        val registered = languages.associateBy { it["scopeName"].asString }
        EditorLanguages.scopes.forEach { assertTrue(it in registered, "$it is not in languages.json") }
        languages.forEach { language ->
            val grammar = File(assets, language["grammar"].asString)
            assertTrue(grammar.isFile, grammar.path)
            assertEquals(language["scopeName"].asString, JsonParser.parseString(grammar.readText()).asJsonObject["scopeName"].asString)
            language["languageConfiguration"]?.let { assertTrue(File(assets, it.asString).isFile, it.asString) }
        }
    }

    @Test
    fun indentationRulesFollowTheLanguage() {
        assertEquals(IndentRules.C_LIKE, EditorLanguages.indentRules("src/window.hpp"))
        assertEquals(IndentRules.PYTHON, EditorLanguages.indentRules("setup.py"))
        assertEquals(IndentRules.BRACKETS, EditorLanguages.indentRules("CMakeLists.txt"))
        assertEquals(IndentRules.MAKE, EditorLanguages.indentRules("Makefile"))
        // Lua's own rules know `then ... end`.
        assertNull(EditorLanguages.indentRules("main.lua"))
        assertNull(EditorLanguages.indentRules("notes.txt"))
    }

    @Test
    fun onlyMakefilesRequireTabs() {
        assertTrue(EditorLanguages.requiresTabs("rules.mk"))
        assertFalse(EditorLanguages.requiresTabs("main.c"))
    }

    @Test
    fun everySymbolKeyTypesItsLabel() {
        for ((label, template) in SYMBOLS) {
            val snippet = Indent(4).expand(template, "")
            assertEquals(label, snippet.text.take(snippet.caret), "key $label")
        }
    }
}
