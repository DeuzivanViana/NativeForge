package io.nativeforge.core.toolchain

import java.io.File
import java.nio.file.Files
import kotlin.io.path.createTempDirectory
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class WasiToolchainTest {

    private val files = createTempDirectory("wasi").toFile()
    private val layout = ToolchainLayout(files)
    private val host = ClangToolchain(layout, Abi.ARM64_V8A)
    private val toolchain = WasiToolchain(host, layout)

    @AfterTest
    fun cleanUp() {
        files.deleteRecursively()
    }

    @Test
    fun `flags target wasi and ignore the android clang config`() {
        val compile = toolchain.baseCompileFlags()
        assertEquals("--no-default-config", compile.first())
        assertTrue("--target=wasm32-wasip1" in compile)
        assertTrue("--sysroot=${File(files, "usr/share/wasi-sysroot").path}" in compile)
        assertTrue("-D_WASI_EMULATED_PROCESS_CLOCKS" in compile)
        assertFalse(compile.any { it.contains("android") })

        val link = toolchain.baseLinkFlags()
        assertTrue("--no-default-config" in link)
        assertTrue("-lwasi-emulated-signal" in link)
        assertFalse(link.any { it.startsWith("-L") || it.contains("rpath") })
    }

    @Test
    fun `reuses the host compilers and environment`() {
        assertEquals(host.cCompiler, toolchain.cCompiler)
        assertEquals(host.environment(), toolchain.environment())
        assertTrue(toolchain.runtimeLibraries().isEmpty())
    }

    @Test
    fun `reports what is missing until the sysroot and linker are installed`() {
        assertEquals(listOf("clang", "wasm-ld (lld)", "WASI sysroot (wasi-libc)"), toolchain.missingComponents())

        File(files, "usr/bin").mkdirs()
        File(files, "usr/bin/clang").writeText("")
        File(files, "usr/bin/wasm-ld").writeText("")
        File(files, "usr/share/wasi-sysroot/lib/wasm32-wasip1").mkdirs()
        File(files, "usr/share/wasi-sysroot/lib/wasm32-wasip1/libc.a").writeText("")
        assertTrue(toolchain.missingComponents().isEmpty())
    }

    @Test
    fun `links wasm builtins into other clang versions`() {
        val builtins = File(files, "usr/lib/clang/22/lib/wasm32-unknown-wasip1")
        builtins.mkdirs()
        File(builtins, "libclang_rt.builtins.a").writeText("rt")
        File(files, "usr/lib/clang/21/include").mkdirs()
        File(files, "usr/lib/clang/21/lib/linux").mkdirs()

        toolchain.linkBuiltins()
        toolchain.linkBuiltins() // idempotent

        val linked = File(files, "usr/lib/clang/21/lib/wasm32-unknown-wasip1")
        assertTrue(Files.isSymbolicLink(linked.toPath()))
        assertEquals("rt", File(linked, "libclang_rt.builtins.a").readText())
        assertFalse(File(files, "usr/lib/clang/21/lib/linux/wasm32-unknown-wasip1").exists())
        assertFalse(Files.isSymbolicLink(builtins.toPath()))
    }

    @Test
    fun `web builds keep only headers outside the termux prefix`() {
        val glm = NativeDependency(
            name = "glm",
            includeDirectories = listOf(File(files, "android-libs/glm/include")),
            libraryDirectories = listOf(File(files, "android-libs/glm/lib")),
            linkLibraries = listOf("glm"),
            runtimeLibraries = listOf(File(files, "android-libs/glm/lib/libglm.so")),
        )
        val gmp = NativeDependency("libgmp", includeDirectories = listOf(File(files, "usr/include")), linkLibraries = listOf("gmp"))

        val web = toolchain.webDependencies(listOf(glm, gmp))

        assertEquals(listOf(NativeDependency("glm", includeDirectories = listOf(File(files, "android-libs/glm/include")))), web)
    }

    @Test
    fun `ncurses projects get the web curses headers and sources instead of the android library`() {
        val ncurses = NativeDependency(
            name = "ncursesw",
            includeDirectories = listOf(File(files, "android-libs/ncursesw/include")),
            libraryDirectories = listOf(File(files, "android-libs/ncursesw/lib")),
            linkLibraries = listOf("ncursesw"),
        )

        val web = toolchain.webDependencies(listOf(ncurses))

        val curses = web.single()
        assertEquals(WasiToolchain.WEB_CURSES, curses.name)
        assertTrue(curses.linkLibraries.isEmpty() && curses.libraryDirectories.isEmpty())
        val include = curses.includeDirectories.single()
        listOf("curses.h", "ncurses.h", "panel.h", "ncursesw/ncurses.h", "ncursesw/curses.h", "ncursesw/panel.h").forEach {
            assertTrue(File(include, it).isFile, it)
        }
        assertTrue(File(include, "curses.h").readText().contains("WINDOW *initscr(void);"))
        assertTrue(File(include, "menu.h").readText().startsWith("#error"), "menus are not available and say so")
        assertEquals(listOf("nfcurses.c", "nfpanel.c"), curses.sources.map { it.name })
        assertTrue(curses.sources.all { it.isFile })
    }

    @Test
    fun `unchanged web curses files are not rewritten`() {
        val source = toolchain.webCurses().sources.first()
        source.setLastModified(1_000_000_000_000)
        toolchain.webCurses()
        assertEquals(1_000_000_000_000, source.lastModified())

        source.writeText("edited")
        toolchain.webCurses()
        assertTrue(source.readText().contains("initscr"))
    }

    @Test
    fun `a curses include in the sources is enough to use web curses`() {
        val src = File(files, "project/src").apply { mkdirs() }
        val plain = File(src, "main.c").apply { writeText("#include <stdio.h>\nint main(void) { return 0; }\n") }
        assertTrue(toolchain.webDependencies(emptyList(), listOf(plain)).isEmpty())

        listOf("#include <ncurses.h>", "#  include <curses.h>", "#include <ncursesw/ncurses.h>", "#include \"panel.h\"").forEach { line ->
            val tui = File(src, "tui.cpp").apply { writeText("$line\nint main() {}\n") }
            assertEquals(listOf(WasiToolchain.WEB_CURSES), toolchain.webDependencies(emptyList(), listOf(plain, tui)).map { it.name }, line)
        }
    }

    @Test
    fun `android curses libraries are dropped from the web link flags`() {
        assertEquals(
            listOf("-lm", "-Wl,--export=foo"),
            toolchain.webLinkerFlags(listOf("-lncursesw", "-lm", "-lpanelw", "-ltinfo", "-Wl,--export=foo", "-lcurses")),
        )
    }

    @Test
    fun `programs that use termios, the terminal size or sigaction get the web terminal headers`() {
        val src = File(files, "project/src").apply { mkdirs() }
        listOf("termios.h", "sys/ioctl.h", "signal.h").forEach { header ->
            val source = File(src, "term.c").apply { writeText("#include <$header>\n") }
            val terminal = toolchain.webDependencies(emptyList(), listOf(source)).single()
            assertEquals(WasiToolchain.WEB_TERMINAL, terminal.name)
            assertTrue(File(terminal.includeDirectories.single(), header).isFile, header)
        }
    }

    private val runtime = NativeDependency(
        name = WasiToolchain.PYTHON_PACKAGE,
        includeDirectories = listOf(File(files, "android-libs/python-wasi/include/python3.14")),
        libraryDirectories = listOf(File(files, "android-libs/python-wasi/lib")),
        linkLibraries = listOf("python3.14"),
    )
    private val cython = File(files, "android-libs/cython/share/cython/cython.py")

    private fun source(name: String, text: String) = File(files, "project/src/$name").apply { parentFile.mkdirs(); writeText(text) }

    private fun installPython() {
        toolchain.python.apply { parentFile.mkdirs(); writeText("") }
        File(files, "android-libs/python-wasi/lib/libpython3.14.a").apply { parentFile.mkdirs(); writeText("") }
    }

    @Test
    fun `cython modules are compiled to C and linked with python for wasm`() {
        installPython()
        val main = source("main.pyx", "print('hi')")
        val helper = source("helper.pyx", "")
        val python = toolchain.webPython(runtime, cython, main.parentFile, listOf(helper, main), listOf(source("stats.c", "double mean(void) { return 0; }")))

        assertEquals(runtime.includeDirectories, python.includeDirectories)
        // No library folders: they would add an -rpath, which wasm-ld refuses.
        assertTrue(python.libraryDirectories.isEmpty())
        assertEquals(File(files, "android-libs/python-wasi/lib/libpython3.14.a").path, python.linkFlags.first())
        val generator = python.generators.single()
        assertEquals(toolchain.python, generator.program)
        assertTrue(generator.compileOutput)
        // main.pyx is the program; helper.pyx only a module.
        assertEquals(listOf(cython.path, "--embed"), generator.inputArguments[main])
        assertEquals(listOf(cython.path), generator.inputArguments[helper])
    }

    @Test
    fun `a C program that starts python itself keeps its own main`() {
        installPython()
        val module = source("engine.pyx", "")
        val main = source("main.c", "#include <Python.h>\n\nint main(int argc, char **argv) {\n}\n")
        val python = toolchain.webPython(runtime, cython, main.parentFile, listOf(module), listOf(main))
        assertEquals(listOf(cython.path), python.generators.single().inputArguments[module])
    }

    @Test
    fun `python is used by cython modules and by C that includes its header`() {
        assertFalse(toolchain.usesPython(emptyList(), listOf(source("a.c", "#include <stdio.h>\n"))))
        assertTrue(toolchain.usesPython(emptyList(), listOf(source("b.c", "#include <Python.h>\n"))))
        assertTrue(toolchain.usesPython(listOf(source("c.pyx", "")), emptyList()))
    }
}
