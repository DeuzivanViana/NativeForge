package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.SingleSourceBuildSystem
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.toolchain.CodeGenerator
import io.nativeforge.core.toolchain.NativeDependency
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue

/** Packages' code generators (the Slint compiler) in the built-in build. */
class CodeGeneratorTest {

    private val root: File = Files.createTempDirectory("nf-gen").toFile()
    private val toolchain = FakeToolchain(File(root, "toolchain"))
    private val compiler = File(root, "slint/bin/slint-compiler")
    private val slint = NativeDependency(
        name = "slint",
        generators = listOf(
            CodeGenerator(
                inputExtension = "slint",
                program = compiler,
                arguments = listOf("{input}", "-o", "{output}", "--depfile", "{depfile}", "--style", "material"),
                output = "{name}.h",
            ),
        ),
    )

    private fun project(vararg files: Pair<String, String>): Project {
        val dir = File(root, "dash")
        files.forEach { (path, content) -> File(dir, path).apply { parentFile.mkdirs(); writeText(content) } }
        return Project(dir, ProjectConfig(name = "dash", runtime = RuntimeKind.SDL3))
    }

    private fun request(project: Project) = BuildRequest(project, toolchain, dependencies = listOf(slint))

    @Test
    fun `slint files are compiled to headers before the C++ files`() {
        val project = project("src/main.cpp" to "#include \"app.h\"", "src/ui/app.slint" to "export component App {}")
        val plan = SingleSourceBuildSystem().plan(request(project))

        val generate = plan.steps.first()
        assertEquals("Generating app.h from ui/app.slint", generate.description)
        assertTrue(!generate.parallel, "the compile steps after it need the header")
        val generated = File(project.buildDirectory, "debug/generated")
        assertEquals(
            listOf(
                compiler.path, File(project.root, "src/ui/app.slint").path,
                "-o", File(generated, "app.h").path,
                "--depfile", File(generated, "app.h.d").path,
                "--style", "material",
            ),
            generate.process.command,
        )
        val compile = plan.steps.first { it.description.contains("main.cpp") }.process.command
        assertTrue("-I${generated.path}" in compile, "generated headers are on the include path")
        assertTrue(CompileDatabase.commands(request(project)).single().arguments.contains("-I${generated.path}"))
    }

    @Test
    fun `projects without generators get no extra include path`() {
        val project = project("src/main.cpp" to "int main(){}")
        val compile = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain)).steps.first().process.command
        assertTrue(compile.none { it.endsWith("/generated") })
    }

    @Test
    fun `an up to date header is not generated again and a changed one rebuilds its users`() {
        val project = project("src/main.cpp" to "#include \"app.h\"", "src/app.slint" to "export component App {}")
        val system = SingleSourceBuildSystem()
        val first = system.plan(request(project))
        assertEquals(3, first.steps.size)

        // Simulate the Slint compiler and clang writing their outputs and depfiles.
        val past = System.currentTimeMillis() - 60_000
        val slintFile = File(project.root, "src/app.slint").apply { setLastModified(past) }
        File(project.root, "src/main.cpp").setLastModified(past)
        val header = File(project.buildDirectory, "debug/generated/app.h").apply { writeText("// app"); setLastModified(past + 1000) }
        File(header.path + ".d").writeText("${header.path}: ${slintFile.path}\n")
        val obj = File(project.buildDirectory, "debug/obj/main.cpp.o").apply { writeText("obj"); setLastModified(past + 2000) }
        File(project.buildDirectory, "debug/obj/main.cpp.d").writeText("${obj.path}: ${project.root}/src/main.cpp ${header.path}\n")
        first.artifact.file.apply { writeText("elf"); setLastModified(past + 3000) }
        assertEquals(0, system.plan(request(project)).steps.size)

        // Editing the .slint file regenerates the header and recompiles main.cpp, which includes it.
        slintFile.setLastModified(past + 5000)
        val steps = system.plan(request(project)).steps.map { it.description }
        assertEquals(listOf("Generating app.h from app.slint", "Compiling main.cpp", "Linking libmain.so"), steps)
    }

    @Test
    fun `two files that would write the same header are reported`() {
        val project = project("src/main.cpp" to "", "src/a/app.slint" to "", "src/b/app.slint" to "")
        val error = assertFailsWith<IllegalArgumentException> { SingleSourceBuildSystem().plan(request(project)) }
        assertTrue("rename one of them" in error.message.orEmpty())
    }
}
