package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** The developer tool examples: Bitsmith, Strata, Spacemap, Seismo and Tracer. */
class ToolTemplatesTest {

    private fun generate(id: String, language: Language, buildSystem: BuildSystemKind = BuildSystemKind.SINGLE) =
        ProjectTemplates.byId(id)!!.generate("demo", ProjectOptions(language = language, buildSystem = buildSystem))

    private fun sourceFiles(project: GeneratedProject): Set<String> =
        project.files.keys.filter { it.startsWith("src/") || it.startsWith("include/") }.toSet()

    @Test
    fun `Bitsmith is a C terminal program on ncurses, split into modules with its own algorithms`() {
        val project = generate("ncurses-bitsmith", Language.C)
        assertEquals(RuntimeKind.CONSOLE, project.config.runtime)
        assertEquals(listOf("ncursesw"), project.config.packages)
        assertEquals(TemplateCategory.EXAMPLE, ProjectTemplates.byId("ncurses-bitsmith")!!.category)
        val expected = listOf("main", "ui", "crypto", "codec", "tools").map { "src/$it.c" } + "include/bitsmith.h" + "include/ui.h"
        assertEquals(expected.toSet(), sourceFiles(project))
        // Asking for C++ still gives the C sources.
        assertEquals(expected.toSet(), sourceFiles(generate("ncurses-bitsmith", Language.CPP)))

        // Hashes from the standards, checked against published vectors at run time.
        val crypto = project.files.getValue("src/crypto.c")
        assertTrue("0x428a2f98d728ae22ULL" in crypto && "0xd76aa478" in crypto && "0xedb88320u" in crypto)
        val tools = project.files.getValue("src/tools.c")
        assertTrue("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0" in tools, "1M x 'a' SHA-256 vector")
        assertTrue("94287082" in tools && "46119246" in tools && "90693936" in tools, "RFC 6238 TOTP vectors")
        assertTrue("arc4random_buf" in tools && "random_below" in tools)

        // Wide-character input, taps, copying through the terminal and file hashing off the UI thread.
        val ui = project.files.getValue("src/ui.c")
        assertTrue("#define NCURSES_WIDECHAR 1" in ui && "\\033]52;c;" in ui && "mousemask(" in ui)
        val main = project.files.getValue("src/main.c")
        assertTrue("pthread_create(&job.thread" in main && "get_wch(&key)" in main && "self_test(tests" in main)
        // JWT signatures are compared without stopping at the first different byte.
        assertTrue("diff |= mac[i] ^ (uint8_t)signature.data[i]" in main)
        assertTrue("@PROJECT_NAME@" !in project.files.values.joinToString("\n"))
    }

    @Test
    fun `Strata is an ImGui SQLite workbench that opens files read-only and runs SQL off the UI thread`() {
        val project = generate("imgui-strata", Language.CPP)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals(listOf("sdl3", "imgui", "opengles", "sqlite3"), project.config.packages)
        assertEquals("c++20", project.config.standard)
        assertTrue(AppPermission.STORAGE.isIn(project.config.export.permissions))
        assertTrue(AppPermission.ALL_FILES.isIn(project.config.export.permissions))
        val expected = listOf("main", "ui", "views", "db", "sample", "platform").map { "src/$it.cpp" } + "include/strata.h" + "include/app.h"
        assertEquals(expected.toSet(), sourceFiles(project))
        assertTrue("SDL_CreateWindow(\"demo\"" in project.files.getValue("src/main.cpp"))

        // Read-only unless the person allows writes; statements that write are refused before they run.
        val db = project.files.getValue("src/db.cpp")
        assertTrue("SQLITE_OPEN_READONLY" in db && "sqlite3_stmt_readonly(stmt)" in db && "sqlite3_interrupt" in project.files.getValue("include/strata.h"))
        assertTrue("\"SQLite format 3\", 16" in db, "files are recognised by their header")
        assertTrue("PRAGMA integrity_check" in db && "PRAGMA foreign_key_check" in db && "sqlite3_error_offset" in db)
        val views = project.files.getValue("src/views.cpp")
        assertTrue("std::async(std::launch::async, [db, sql]" in views && "BeginPopupModal(\"Allow writes?\"" in views)
        assertTrue("ImGuiListClipper" in views && "EXPLAIN QUERY PLAN" in views)
        // Fingers scroll lists: a drag cancels the press on whatever is under it.
        assertTrue("ClearActiveID()" in project.files.getValue("src/ui.cpp"))
        assertTrue("\"getExternalStorageDirectory\"" in project.files.getValue("src/platform.cpp"))
    }
}
