package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** The developer tool examples: Bitsmith, Strata, Spacemap, Seismo, Tracer and Quanta. */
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

    @Test
    fun `Spacemap measures storage without following links and deletes only on a long press`() {
        val project = generate("sdl3-spacemap", Language.C)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals(listOf("sdl3", "sdl3-ttf"), project.config.packages)
        assertTrue(AppPermission.STORAGE.isIn(project.config.export.permissions))
        assertTrue(AppPermission.ALL_FILES.isIn(project.config.export.permissions))
        val expected = listOf("main", "ui", "scan", "treemap", "dupes", "platform").map { "src/$it.c" } + "include/spacemap.h"
        assertEquals(expected.toSet(), sourceFiles(project))
        assertEquals(expected.toSet(), sourceFiles(generate("sdl3-spacemap", Language.CPP)))

        // The walk never follows symbolic links (a link to ".." would loop) and stays on one file system.
        val scan = project.files.getValue("src/scan.c")
        assertTrue("fstatat(fd, name, &info, AT_SYMLINK_NOFOLLOW)" in scan && "O_NOFOLLOW" in scan)
        assertTrue("info.st_dev != device" in scan && "SDL_CreateThread(scan_thread" in scan)
        assertTrue("FTW_DEPTH | FTW_PHYS" in scan, "deleting a folder does not follow links out of it")
        // Duplicates are confirmed byte for byte, after the cheap size and head checks.
        assertTrue("same_content(" in project.files.getValue("src/dupes.c"))
        val main = project.files.getValue("src/main.c")
        assertTrue("#define HOLD_MS 2000" in main && "delete_selected()" in main)
        assertTrue("forget_dupes();" in main, "the duplicate finder stops before the tree changes")
        assertTrue("SDL_HINT_ANDROID_TRAP_BACK_BUTTON" in main && "SDL_CreateWindowAndRenderer(\"demo\"" in main)
        assertTrue("MANAGE_APP_ALL_FILES_ACCESS_PERMISSION" in project.files.getValue("src/platform.c"))
    }

    @Test
    fun `Seismo reads sensors on its own looper thread and stops them in the background`() {
        val project = generate("raylib-seismo", Language.CPP)
        assertEquals(RuntimeKind.NATIVE_ACTIVITY, project.config.runtime)
        assertEquals(listOf("raylib"), project.config.packages)
        assertTrue(AppPermission.SENSORS.isIn(project.config.export.permissions))
        val expected = listOf("main", "sensors", "dsp", "ui", "views").map { "src/$it.cpp" } + "include/seismo.h"
        assertEquals(expected.toSet(), sourceFiles(project))

        val sensors = project.files.getValue("src/sensors.cpp")
        assertTrue("ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS)" in sensors && "ALooper_wake(looper)" in sensors)
        assertTrue("ASensorEventQueue_enableSensor" in sensors && "ASensorEventQueue_setEventRate" in sensors)
        // Only API 24 calls: registerSensor() and getInstanceForPackage() need API 26.
        assertTrue("ASensorEventQueue_registerSensor" !in sensors && "fdopen(fd" in sensors)
        val dsp = project.files.getValue("src/dsp.cpp")
        assertTrue("fftInPlace" in dsp && "0.5 - 0.5 * std::cos" in dsp, "FFT with a Hann window")
        val main = project.files.getValue("src/main.cpp")
        assertTrue("kCommandPause" in main && "glue->onAppCmd = onAppCmd" in main, "sensors stop while the app is in the background")
        assertTrue("io.nativeforge.feature.runner.FileOpener" in main && "InitWindow(0, 0, \"demo\")" in main)
    }

    @Test
    fun `Tracer runs its network tools off the UI thread with unprivileged sockets and validated DNS parsing`() {
        val project = generate("lvgl-tracer", Language.C)
        assertEquals(RuntimeKind.SDL2, project.config.runtime)
        assertEquals(listOf("sdl2", "lvgl"), project.config.packages)
        assertTrue(AppPermission.INTERNET.isIn(project.config.export.permissions))
        val expected = listOf("main", "ui", "dns", "probe", "java").map { "src/$it.c" } + "include/tracer.h"
        assertEquals(expected.toSet(), sourceFiles(project))
        assertEquals(expected.toSet(), sourceFiles(generate("lvgl-tracer", Language.CPP)))

        // Ping and traceroute need no root: ICMP datagram sockets, router replies from the error queue.
        val probe = project.files.getValue("src/probe.c")
        assertTrue("SOCK_DGRAM | SOCK_CLOEXEC" in probe && "IPPROTO_ICMP)" in probe)
        assertTrue("IP_RECVERR" in probe && "MSG_ERRQUEUE" in probe)
        assertTrue("arc4random_buf(&id" in probe, "DNS query IDs are random")
        // Compression pointers may only point backwards, so a hostile answer cannot loop.
        assertTrue("target >= at" in project.files.getValue("src/dns.c"))
        val java = project.files.getValue("src/java.c")
        assertTrue("getPeerCertificates" in java && "(Ljava/net/Socket;Ljava/lang/String;IZ)Ljava/net/Socket;" in java, "TLS with SNI")
        assertTrue("setInstanceFollowRedirects" in java, "redirects are shown one by one")
        val main = project.files.getValue("src/main.c")
        assertTrue("@PROJECT_NAME@" !in main && "lv_nativeforge_data_dir(\"demo\")" in main)
    }

    @Test
    fun `Quanta builds Cython modules with CMake into a C program that embeds Python`() {
        val template = ProjectTemplates.byId("cython-quanta")!!
        assertEquals(TemplateCategory.EXAMPLE, template.category)
        assertEquals(listOf(BuildSystemKind.CMAKE), template.buildSystems)
        // Cython is the bundled package (pip fails on the phone); Python comes from the Termux repository.
        assertEquals(listOf("cython"), template.requiredPackages)
        assertEquals(listOf("python"), template.downloadedPackages)
        val project = generate("cython-quanta", Language.C, BuildSystemKind.SINGLE)
        assertEquals(BuildSystemKind.CMAKE, project.config.buildSystem, "only CMake can run Cython")
        assertEquals(RuntimeKind.CONSOLE, project.config.runtime)
        assertEquals(listOf("cython", "python"), project.config.packages)
        val pyx = listOf("qnum", "qexpr", "qplot", "qbench", "quanta").map { "src/$it.pyx" }
        val expected = pyx + listOf("src/main.c", "src/term.c", "src/qexpr.pxd", "include/host.h", "include/term.h", "include/mulmod.h")
        assertEquals(expected.toSet(), sourceFiles(project))

        // CMake runs Cython on every module, pinned, and links the embedded Python.
        val cmake = project.files.getValue("CMakeLists.txt")
        assertTrue("project(demo LANGUAGES C)" in cmake)
        assertTrue("Development.Embed" in cmake && "Python3::Python" in cmake && "cython==\${QUANTA_CYTHON_VERSION_PIN}" in cmake)
        // The bundled Cython is found through CMAKE_PREFIX_PATH before pip is tried.
        val bundled = cmake.indexOf("\${prefix}/share/cython/Cython/__init__.py")
        assertTrue(bundled in 0 until cmake.indexOf("quanta_find_cython(QUANTA_CYTHON_VERSION)"), "bundled Cython is checked first")
        assertTrue("set(PYX_MODULES qnum qexpr qplot qbench quanta)" in cmake && "add_executable(main" in cmake)
        pyx.forEach { assertTrue("# cython: language_level=3" in project.files.getValue(it), it) }

        // C registers the compiled modules and calls their public API; Cython calls back into C.
        val main = project.files.getValue("src/main.c")
        assertTrue("PyImport_AppendInittab(\"quanta\", PyInit_quanta)" in main && "#include \"quanta.h\"" in main)
        assertTrue("PyConfig_InitIsolatedConfig" in main && "config.install_signal_handlers = 0" in main)
        val api = project.files.getValue("src/quanta.pyx")
        assertTrue("cdef public int quanta_run(" in api && "cdef public void quanta_highlight(" in api && "cdef public int quanta_complete(" in api)

        // The fast paths are typed C without the GIL; big numbers fall back to Python integers.
        val num = project.files.getValue("src/qnum.pyx")
        assertTrue("cdef bint is_prime_u64(uint64_t n) noexcept nogil" in num && "strong_lucas" in num && "pollard_pm1" in num)
        assertTrue("unsigned __int128" in project.files.getValue("include/mulmod.h"), "64-bit mulmod without overflow")
        val expr = project.files.getValue("src/qexpr.pyx")
        assertTrue("cdef double fv(self, double x) noexcept nogil" in expr && "MAX_BITS" in expr && "MAX_DEPTH" in expr)
        assertTrue("@PROJECT_NAME@" !in project.files.values.joinToString("\n"))
    }
}
