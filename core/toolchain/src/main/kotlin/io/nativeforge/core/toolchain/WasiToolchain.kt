package io.nativeforge.core.toolchain

import io.nativeforge.core.common.process.ExecPolicy
import java.io.File
import java.nio.file.Files
import java.nio.file.LinkOption

/**
 * Builds console programs as WebAssembly (`wasm32-wasip1`) with the device's clang and
 * wasm-ld, against the WASI sysroot of Termux's `wasi-libc` package.
 *
 * It runs the same binaries as [host] (environment, parallelism), so only flags and
 * readiness differ. `--no-default-config` keeps clang from reading the `clang.cfg` that
 * [ClangToolchain.prepare] writes: its Android target, `-L<prefix>/lib` (which holds
 * Android's libc.a) and `-rpath` would break a wasm link.
 */
class WasiToolchain(
    private val host: Toolchain,
    private val layout: ToolchainLayout,
) : Toolchain by host {

    val sysroot: File get() = layout.wasiSysroot
    val linker: File get() = File(layout.binDir, "wasm-ld")

    override fun prepare() {
        host.prepare()
        linkBuiltins()
    }

    override val execPolicy: ExecPolicy get() = host.execPolicy

    override fun environment(): Map<String, String> = host.environment()

    override fun baseCompileFlags(): List<String> = targetFlags() + listOf(
        "-fdiagnostics-color=never",
        "-DNATIVEFORGE_WEB=1",
    ) + EMULATIONS.map { "-D_WASI_EMULATED_${it.uppercase().replace('-', '_')}" }

    override fun baseLinkFlags(): List<String> = targetFlags() + listOf(
        // wasm-ld's default stack is 64 KiB, which recursive programs overflow quickly.
        "-Wl,-z,stack-size=$STACK_SIZE",
    ) + EMULATIONS.map { "-lwasi-emulated-$it" }

    /** A wasm module needs nothing next to it: libc and libc++ are linked statically. */
    override fun runtimeLibraries(): List<File> = emptyList()

    override fun missingComponents(): List<String> = buildList {
        if (!cCompiler.exists()) add("clang")
        if (!linker.exists()) add("wasm-ld (lld)")
        if (!File(sysroot, "lib/$TARGET/libc.a").isFile) add("WASI sysroot ($PACKAGE)")
    }

    /**
     * What installed packages can give a wasm build: only their headers, so header-only
     * libraries (glm, nlohmann-json, stb...) keep working. Their compiled libraries are
     * Android ELF files that wasm-ld cannot link, and headers in the Termux prefix
     * (`<prefix>/include`, which also holds Android's libc headers) would shadow
     * wasi-libc's, so both are left out.
     *
     * ncurses is the exception: programs that use it (by package, or by including a curses
     * header in one of [sources]) get [webCurses], an implementation for the web page's
     * terminal that is compiled with the program. In the same way, programs that include
     * `<termios.h>`, `<sys/ioctl.h>` or `<signal.h>` get [webTerminal].
     *
     * Python is the other exception; it takes more than the project's packages: [webPython].
     */
    fun webDependencies(dependencies: List<NativeDependency>, sources: List<File> = emptyList()): List<NativeDependency> {
        val curses = dependencies.any { it.name in CURSES_PACKAGES } || usesCurses(sources)
        val headers = dependencies.filterNot { it.name in CURSES_PACKAGES }.mapNotNull { dep ->
            val dirs = dep.includeDirectories.filterNot { it.toPath().normalize().startsWith(layout.prefix.toPath().normalize()) }
            if (dirs.isEmpty()) null else NativeDependency(dep.name, includeDirectories = dirs)
        }
        return buildList {
            if (curses) add(webCurses())
            if (includes(sources, TERMINAL_INCLUDE)) add(webTerminal())
            addAll(headers)
        }
    }

    /**
     * Python for a web build: [runtime] (the [PYTHON_PACKAGE] package) holds the interpreter and
     * its standard library as one static library, and Cython, run from [cython] (its `cython.py`)
     * with the device's Python, turns each of the project's [modules] (`.pyx` files, below
     * [sourceDirectory]) into C that is compiled with the program.
     *
     * The program is a Cython module (Cython writes its `main()`) unless one of the project's C or
     * C++ [sources] has a `main()`: then it is a C program that starts Python itself.
     */
    fun webPython(runtime: NativeDependency, cython: File?, sourceDirectory: File, modules: List<File>, sources: List<File>): NativeDependency {
        val generators = if (modules.isEmpty()) {
            emptyList()
        } else {
            val script = requireNotNull(cython) { "The cython package is not installed" }
            require(python.exists()) { "Cython needs python, which is not installed. Install the python package in Packages." }
            val program = if (includes(sources, MAIN_FUNCTION)) null else modules.singleOrNull() ?: modules.firstOrNull { it.nameWithoutExtension == "main" }
            listOf(
                CodeGenerator(
                    inputExtension = CYTHON_EXTENSION,
                    program = python,
                    arguments = listOf("-3", "--fast-fail", "-M", "-I", sourceDirectory.path, "{input}", "-o", "{output}"),
                    output = "{name}.c",
                    compileOutput = true,
                    depFile = "{output}.dep",
                    inputArguments = modules.associateWith { listOf(script.path) + if (it == program) listOf("--embed") else emptyList() },
                ),
            )
        }
        val libraries = runtime.linkLibraries.flatMap { name -> runtime.libraryDirectories.map { File(it, "lib$name.a") } }.filter { it.isFile }
        return NativeDependency(
            name = WEB_PYTHON,
            includeDirectories = runtime.includeDirectories,
            // By path: library folders would add an rpath, which wasm-ld does not know.
            linkFlags = libraries.map { it.path } + "-Wl,-z,stack-size=$PYTHON_STACK_SIZE",
            generators = generators,
        )
    }

    /** True when a web build of the project needs [webPython]: it has Cython modules or includes `<Python.h>`. */
    fun usesPython(modules: List<File>, sources: List<File>): Boolean = modules.isNotEmpty() || includes(sources, PYTHON_INCLUDE)

    /**
     * Linker flags of the project without the Android curses libraries (`-lncursesw`,
     * `-lpanelw`, `-ltinfo`...), which [webCurses] replaces in a web build.
     */
    fun webLinkerFlags(flags: List<String>): List<String> = flags.filterNot { CURSES_LIBRARY_FLAG.matches(it) }

    /**
     * NativeForge's curses for WASI: headers (`curses.h`, `ncurses.h`, `ncursesw/...`,
     * `panel.h`) and sources, unpacked from the app into [webCursesDirectory]. Files are
     * only rewritten when they changed, so incremental builds stay incremental.
     */
    fun webCurses(): NativeDependency {
        val root = webCursesDirectory
        unpack("curses", CURSES_FILES, root)
        return NativeDependency(
            name = WEB_CURSES,
            includeDirectories = listOf(File(root, "include")),
            sources = CURSES_FILES.filter { it.startsWith("src/") }.map { File(root, it) },
        )
    }

    val webCursesDirectory: File get() = File(layout.filesDir, "wasm-libs/curses")

    /**
     * Headers for what wasi-libc leaves out and terminal programs use: `<termios.h>`, the
     * terminal size in `<sys/ioctl.h>` and `sigaction()` in `<signal.h>`. Turning ECHO off
     * tells the web page to stop showing what is typed.
     */
    fun webTerminal(): NativeDependency {
        val root = File(layout.filesDir, "wasm-libs/terminal")
        unpack("terminal", TERMINAL_FILES, root)
        return NativeDependency(name = WEB_TERMINAL, includeDirectories = listOf(File(root, "include")))
    }

    /** Copies the app's [files] for web builds to [root], rewriting only those that changed. */
    private fun unpack(library: String, files: List<String>, root: File) = files.forEach { path ->
        val bytes = requireNotNull(WasiToolchain::class.java.getResourceAsStream("$RESOURCES/$library/$path")) {
            "Missing web $library file $path"
        }.use { it.readBytes() }
        val target = File(root, path)
        if (!target.isFile || !target.readBytes().contentEquals(bytes)) {
            target.parentFile.mkdirs()
            target.writeBytes(bytes)
        }
    }

    private fun targetFlags() = listOf("--no-default-config", "--target=$TARGET", "--sysroot=${sysroot.path}")

    /**
     * `wasi-libc` installs compiler-rt's wasm builtins into the resource directory of the
     * clang version Termux built it with. When the installed clang is older or newer,
     * clang looks in its own `lib/clang/<major>` and the link fails, so the wasm runtime
     * folders are linked into every resource directory that lacks them.
     */
    internal fun linkBuiltins() {
        val versions = layout.clangResourceRoot.listFiles()?.filter { it.isDirectory } ?: return
        val provided = versions.flatMap { version ->
            File(version, "lib").listFiles().orEmpty().filter { it.isDirectory && isWasmRuntimeDir(it.name) }
        }
        if (provided.isEmpty()) return
        versions.forEach { version ->
            provided.filter { it.parentFile.parentFile != version }.forEach { source ->
                val target = File(version, "lib/${source.name}")
                if (!Files.exists(target.toPath(), LinkOption.NOFOLLOW_LINKS)) {
                    runCatching {
                        target.parentFile.mkdirs()
                        Files.createSymbolicLink(target.toPath(), source.toPath())
                    }
                }
            }
        }
    }

    private fun isWasmRuntimeDir(name: String) = name.startsWith("wasm32") || name.startsWith("wasi")

    companion object {
        const val TARGET = "wasm32-wasip1"

        /** Termux package with the WASI sysroot and wasm builtins (clang and lld come with the toolchain). */
        const val PACKAGE = "wasi-libc"

        const val STACK_SIZE = 1024 * 1024

        /**
         * wasi-libc's opt-in POSIX emulations: signal(), clock()/times(), mmap() and getpid().
         * Each is a small static library, linked only when the program uses it.
         */
        val EMULATIONS = listOf("signal", "process-clocks", "mman", "getpid")

        /** Name of the [webCurses] dependency. */
        const val WEB_CURSES = "curses (web)"

        /** Name of the [webTerminal] dependency. */
        const val WEB_TERMINAL = "terminal (web)"

        /** Name of the [webPython] dependency. */
        const val WEB_PYTHON = "python (web)"

        /** Bundled package with CPython built for WASI, and the one with Cython. */
        const val PYTHON_PACKAGE = "python-wasi"
        const val CYTHON_PACKAGE = "cython"

        const val CYTHON_EXTENSION = "pyx"

        /** CPython stops recursion (RecursionError) at about 4 MB of stack: it needs more than that. */
        const val PYTHON_STACK_SIZE = 8 * 1024 * 1024

        /** Packages that provide ncurses on Android (bundled, or from Termux). */
        val CURSES_PACKAGES = setOf("ncursesw", "ncurses", "ncurses-ui-libs", "pdcurses")

        private val CURSES_LIBRARY_FLAG = Regex("""-l(ncurses|ncursesw|curses|tinfo|tinfow|panel|panelw)""")
        private val CURSES_INCLUDE = Regex("""^\s*#\s*include\s*[<"](?:ncursesw?/)?(?:n?curses|panel)\.h[>"]""", RegexOption.MULTILINE)
        private val TERMINAL_INCLUDE = Regex("""^\s*#\s*include\s*[<"](?:termios|sys/ioctl|signal)\.h[>"]""", RegexOption.MULTILINE)
        private val PYTHON_INCLUDE = Regex("""^\s*#\s*include\s*[<"](?:python3\.\d+/)?Python\.h[>"]""", RegexOption.MULTILINE)
        private val MAIN_FUNCTION = Regex("""^\s*(?:extern\s+"C"\s+)?(?:int|auto)\s+main\s*\(""", RegexOption.MULTILINE)
        private const val RESOURCES = "/io/nativeforge/core/toolchain/wasm"
        private val TERMINAL_FILES = listOf("include/termios.h", "include/sys/ioctl.h", "include/signal.h")
        private val CURSES_FILES = listOf("", "ncursesw/", "ncurses/").flatMap { dir ->
            listOf("curses.h", "ncurses.h", "panel.h", "menu.h", "form.h").map { "include/$dir$it" }
        } + listOf("src/nfcurses.c", "src/nfpanel.c")

        /** True when one of [sources] includes a curses header (`<ncurses.h>`, `<curses.h>`, `<ncursesw/ncurses.h>`...). */
        fun usesCurses(sources: List<File>): Boolean = includes(sources, CURSES_INCLUDE)

        private fun includes(sources: List<File>, pattern: Regex): Boolean = sources.any { file ->
            file.isFile && file.length() < 4L shl 20 && pattern.containsMatchIn(file.readText())
        }
    }
}
