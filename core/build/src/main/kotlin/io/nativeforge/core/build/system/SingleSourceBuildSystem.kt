package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildPlan
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.model.BuildStep
import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.SourceFiles
import java.io.File

/**
 * Built-in build system for projects without a build script: every source under
 * `src/` is compiled to an object file and linked into the program.
 *
 * Builds are incremental. Each object is rebuilt only when its source, one of
 * the headers recorded in its clang depfile (`-MMD`), or the compile flags changed.
 * Sources are compiled on several cores at once; only the link waits for all of them.
 *
 * Optional speed-ups: ccache in front of the compiler when installed ([CompilerCache]), a
 * precompiled header ([io.nativeforge.core.project.model.ProjectConfig.precompiledHeader]),
 * and ThinLTO with a cache for release builds when the linker is lld.
 */
class SingleSourceBuildSystem(
    private val upToDate: IncrementalChecker = IncrementalChecker(),
) : BuildSystem {

    override val kind: BuildSystemKind = BuildSystemKind.SINGLE

    override fun plan(request: BuildRequest): BuildPlan {
        val project = request.project
        val toolchain = request.toolchain
        val outputDir = project.buildDirectory(request.buildType)
        val objectDir = File(outputDir, "obj")
        require(SafeFiles.resolveInside(project.root, project.config.sourceDir.ifBlank { "." }) != null) {
            "The source folder must be inside the project: ${project.config.sourceDir}"
        }
        val sources = SourceFiles.collectSources(project.sourceDirectory)
        require(sources.isNotEmpty()) { "No C/C++ source files found in ${project.sourceDirectory}" }

        val env = toolchain.programEnvironment()
        val thinLto = CompilerFlags.usesThinLto(request)
        // Colors first, so a -fdiagnostics-color in the project's own flags wins.
        val commonFlags = listOf(CompilerFlags.COLOR_DIAGNOSTICS) + CompilerFlags.compile(request) +
            if (thinLto) listOf("-flto=thin") else emptyList()
        val usesCpp = project.config.language == Language.CPP || sources.any(SourceFiles::isCppSource)

        val steps = mutableListOf<BuildStep>()

        // Code generators first (the Slint compiler turns ui.slint into ui.h): sources and the
        // precompiled header may include what they write.
        val generated = generatorSteps(request, env)
        steps += generated.map { it.first }
        // Outputs about to be rewritten still carry their old time: objects that include them are stale.
        val regenerated = generated.map { it.second }.toSet()
        fun includesRegenerated(depFile: File) = regenerated.isNotEmpty() && depFile.isFile &&
            IncrementalChecker.parseDepFile(depFile.readText()).any { File(it) in regenerated }

        // The precompiled header, once per language in use: a C++ PCH cannot serve C files.
        // Built before the objects (not parallel), which then load it with -include-pch.
        val header = precompiledHeader(request)
        val pchFiles = mutableMapOf<Boolean, File>()
        var pchRebuilt = false
        if (header != null) {
            sources.filterNot(SourceFiles::isAssembly).map(SourceFiles::isCppSource).distinct().sorted().forEach { isCpp ->
                val pch = File(objectDir, "pch/${header.name}.${if (isCpp) "cxx" else "c"}.pch")
                val depFile = File(pch.path + ".d")
                val command = buildList {
                    add((if (isCpp) toolchain.cxxCompiler else toolchain.cCompiler).path)
                    addAll(commonFlags)
                    languageStandard(request, isCpp)?.let { add("-std=$it") }
                    addAll(listOf("-x", if (isCpp) "c++-header" else "c-header", header.path))
                    // No build time inside the PCH: ccache can then reuse objects compiled with it.
                    addAll(listOf("-Xclang", "-fno-pch-timestamp"))
                    addAll(listOf("-MMD", "-MF", depFile.path, "-o", pch.path))
                }
                if (includesRegenerated(depFile) || !upToDate.isObjectUpToDate(header, pch, depFile, command)) {
                    steps += BuildStep("Precompiling ${header.name}" + if (isCpp) " (C++)" else " (C)", ProcessSpec(command, project.root, env))
                    upToDate.recordPending(pch, command)
                    pchRebuilt = true
                }
                pchFiles[isCpp] = pch
            }
        }

        // Libraries shipped as source build next to the project's files, in their own folder.
        val librarySources = request.dependencies.flatMap { dep ->
            val folder = "deps/" + dep.name.replace(Regex("[^A-Za-z0-9_.-]"), "_")
            dep.sources.map { it to "$folder/${it.name}" }
        }
        val compiled = sources.map { it to it.relativeTo(project.sourceDirectory).path } + librarySources
        val objects = compiled.map { (source, relative) ->
            val objectFile = File(objectDir, "$relative.o")
            val depFile = File(objectDir, "$relative.d")
            val isCpp = SourceFiles.isCppSource(source)
            val compiler = if (isCpp) toolchain.cxxCompiler else toolchain.cCompiler
            val pch = if (SourceFiles.isAssembly(source)) null else pchFiles[isCpp]
            val command = CompilerCache.wrap(
                request,
                buildList {
                    add(compiler.path)
                    addAll(commonFlags)
                    languageStandard(request, isCpp)?.let { add("-std=$it") }
                    pch?.let { addAll(listOf("-include-pch", it.path)) }
                    addAll(listOf("-MMD", "-MF", depFile.path, "-c", source.path, "-o", objectFile.path))
                },
            )
            val stale = (pch != null && pchRebuilt) || includesRegenerated(depFile) ||
                !upToDate.isObjectUpToDate(source, objectFile, depFile, command, listOfNotNull(pch))
            if (stale) {
                steps += BuildStep(
                    description = "Compiling $relative",
                    process = ProcessSpec(command, project.root, env),
                    parallel = true, // objects only depend on their own source
                )
                upToDate.recordPending(objectFile, command)
            }
            objectFile
        }

        val artifactFile = CompilerFlags.artifactFile(request, outputDir)
        val linkCommand = buildList {
            add((if (usesCpp) toolchain.cxxCompiler else toolchain.cCompiler).path)
            add(CompilerFlags.COLOR_DIAGNOSTICS)
            addAll(objects.map { it.path })
            add("-o")
            add(artifactFile.path)
            if (thinLto) {
                add("-flto=thin")
                // Unchanged modules are not optimized again on the next release link.
                add("-Wl,--thinlto-cache-dir=${File(objectDir, "thinlto-cache").path}")
            }
            addAll(CompilerFlags.link(request))
        }
        if (steps.isNotEmpty() || !upToDate.isLinkUpToDate(artifactFile, objects, linkCommand)) {
            steps += BuildStep("Linking ${artifactFile.name}", ProcessSpec(linkCommand, project.root, env))
            upToDate.recordPending(artifactFile, linkCommand)
        }

        return BuildPlan(
            steps = steps,
            artifact = BuildArtifact(artifactFile, CompilerFlags.artifactKind(request), CompilerFlags.runtimeLibraries(request)),
            // Cores, limited by free memory: each clang can take several hundred MB on a phone.
            parallelJobs = toolchain.parallelJobs,
        )
    }

    /**
     * One step per project file a package's [io.nativeforge.core.toolchain.CodeGenerator] handles,
     * skipped when the generated file is newer than its input and every file in its depfile.
     * Not parallel: the compile steps that follow need their output.
     */
    private fun generatorSteps(request: BuildRequest, env: Map<String, String>): List<Pair<BuildStep, File>> {
        val generators = request.dependencies.flatMap { it.generators }
        if (generators.isEmpty()) return emptyList()
        val project = request.project
        val outputDir = CompilerFlags.generatedDirectory(request)
        val outputs = mutableMapOf<File, File>()
        return generators.flatMap { generator ->
            SourceFiles.collectFiles(project.sourceDirectory) { it.extension.equals(generator.inputExtension, ignoreCase = true) }
                .mapNotNull { input ->
                    val name = generator.output.replace("{name}", input.nameWithoutExtension)
                    val output = requireNotNull(SafeFiles.resolveInside(outputDir, name)) { "Generated file outside the build folder: $name" }
                    outputs.put(output, input)?.let { other ->
                        throw IllegalArgumentException("${other.name} and ${input.relativeTo(project.root).path} both generate ${output.name}: rename one of them")
                    }
                    val depFile = File(output.path + ".d")
                    val usesDepFile = generator.arguments.any { "{depfile}" in it }
                    val command = listOf(generator.program.path) + generator.arguments.map {
                        it.replace("{input}", input.path).replace("{output}", output.path).replace("{depfile}", depFile.path)
                    }
                    if (upToDate.isGeneratedUpToDate(input, output, depFile.takeIf { usesDepFile }, command)) return@mapNotNull null
                    upToDate.recordPending(output, command)
                    BuildStep("Generating ${output.name} from ${input.relativeTo(project.sourceDirectory).path}", ProcessSpec(command, project.root, env)) to output
                }
        }
    }

    /** The configured precompiled header, or null. It must exist inside the project. */
    private fun precompiledHeader(request: BuildRequest): File? {
        val path = request.project.config.precompiledHeader?.takeIf { it.isNotBlank() } ?: return null
        val file = requireNotNull(SafeFiles.resolveInside(request.project.root, path)) {
            "The precompiled header must be inside the project: $path"
        }
        require(file.isFile) { "Precompiled header not found: $path (Build settings)" }
        return file
    }

    private fun languageStandard(request: BuildRequest, isCpp: Boolean): String? {
        val configured = request.project.config.standard
        val configuredIsCpp = configured.startsWith("c++") || configured.startsWith("gnu++")
        return when {
            isCpp == configuredIsCpp -> configured
            isCpp -> Language.CPP.defaultStandard
            else -> Language.C.defaultStandard
        }
    }
}

/**
 * Decides whether outputs must be rebuilt. The command used to produce each
 * output is stored next to it (`<output>.cmd`) so flag changes trigger rebuilds.
 */
class IncrementalChecker {

    /** [extraInputs]: files the depfile may not list, such as a precompiled header. */
    fun isObjectUpToDate(
        source: File,
        objectFile: File,
        depFile: File,
        command: List<String>,
        extraInputs: List<File> = emptyList(),
    ): Boolean {
        if (!objectFile.isFile || !depFile.isFile || !commandMatches(objectFile, command)) return false
        val outputTime = objectFile.lastModified()
        val inputs = parseDepFile(depFile.readText()).map(::File) + source + extraInputs
        return inputs.all { it.isFile && it.lastModified() <= outputTime }
    }

    /**
     * Like [isObjectUpToDate] for a code generator's output. Without a [depFile] (the tool does
     * not write one) only [input] itself is compared.
     */
    fun isGeneratedUpToDate(input: File, output: File, depFile: File?, command: List<String>): Boolean {
        if (depFile != null) return isObjectUpToDate(input, output, depFile, command)
        return output.isFile && commandMatches(output, command) && input.isFile && input.lastModified() <= output.lastModified()
    }

    fun isLinkUpToDate(artifact: File, objects: List<File>, command: List<String>): Boolean {
        if (!artifact.isFile || !commandMatches(artifact, command)) return false
        return objects.all { it.isFile && it.lastModified() <= artifact.lastModified() }
    }

    /**
     * Stores [command] so the next build can compare it, and removes the old [output]. Called
     * before the step runs. The old output has to go: the command file already names the new
     * command, so when the step fails (a new flag the compiler refuses, a library the linker
     * cannot find), an old output left in place would pass for up to date on the next build,
     * which would then link old objects or run the old program without a word.
     */
    fun recordPending(output: File, command: List<String>) {
        output.parentFile?.mkdirs()
        output.delete()
        commandFile(output).writeText(command.joinToString("\n"))
    }

    private fun commandMatches(output: File, command: List<String>): Boolean {
        val file = commandFile(output)
        return file.isFile && file.readText() == command.joinToString("\n")
    }

    private fun commandFile(output: File) = File(output.path + ".cmd")

    companion object {
        /** Parses a Makefile-style depfile: `out.o: a.c b.h \` with escaped spaces. */
        fun parseDepFile(text: String): List<String> {
            val body = text.replace("\\\n", " ").replace("\\\r\n", " ").substringAfter(": ", "")
            val result = mutableListOf<String>()
            val current = StringBuilder()
            var i = 0
            while (i < body.length) {
                val c = body[i]
                when {
                    c == '\\' && i + 1 < body.length && body[i + 1] == ' ' -> { current.append(' '); i++ }
                    c.isWhitespace() -> if (current.isNotEmpty()) { result += current.toString(); current.clear() }
                    else -> current.append(c)
                }
                i++
            }
            if (current.isNotEmpty()) result += current.toString()
            return result
        }
    }
}
