package io.nativeforge.feature.editor

/**
 * Grammars that another grammar includes or embeds. TextMate resolves an include of another
 * scope when a rule is first used, and sora maps embedded languages when a grammar is added,
 * so these are registered before the grammar that needs them. [TextMateBootstrap] then loads
 * only the grammars of the files that are opened instead of all of them on the first editor.
 * `GrammarDependenciesTest` checks this list against the grammar files.
 */
internal object GrammarDependencies {
    private const val C = "source.c"
    private const val CPP = "source.cpp"
    private const val CPP_MACRO = "source.cpp.embedded.macro"
    private const val GLSL = "source.glsl"
    private const val CSS = "source.css"
    private const val JS = "source.js"
    private const val JAVA = "source.java"
    private const val HTML = "text.html.basic"

    private val BY_SCOPE: Map<String, Set<String>> = mapOf(
        // Raw string literals such as R"glsl(...)" are colored as GLSL.
        CPP to setOf(CPP_MACRO, GLSL),
        CPP_MACRO to setOf(CPP, GLSL),
        // ffi.cdef[[ ... ]] holds C declarations.
        "source.lua" to setOf(C),
        HTML to setOf(CSS, JS),
        // <% %> blocks in JSP-style XML.
        "text.xml" to setOf(JAVA),
        // Fenced code blocks.
        "text.html.markdown" to setOf(
            C, CPP, GLSL, CSS, JS, JAVA, HTML,
            "source.asm.x86_64", "source.batchfile", "source.cmake", "source.diff", "source.dockerfile",
            "source.hlsl", "source.ini", "source.json", "source.json.comments", "source.kotlin", "source.llvm",
            "source.lua", "source.makefile", "source.meson", "source.ninja", "source.proto", "source.python",
            "source.rust", "source.shell", "source.sql", "source.wgsl", "source.yaml", "source.zig", "text.xml",
        ),
    )

    /** Scopes [scope] includes or embeds directly. */
    fun of(scope: String): Set<String> = BY_SCOPE[scope].orEmpty()

    /** [scope] and everything it needs, each once, dependencies first and [scope] last. */
    fun loadOrder(scope: String): List<String> {
        val order = LinkedHashSet<String>()
        val visiting = HashSet<String>()
        fun visit(current: String) {
            if (current in order || !visiting.add(current)) return
            of(current).sorted().forEach(::visit)
            order += current
        }
        visit(scope)
        return order.toList()
    }
}
