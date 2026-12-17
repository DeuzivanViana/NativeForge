package io.nativeforge.feature.editor

import io.github.rosemoe.sora.langs.textmate.registry.GrammarRegistry
import io.github.rosemoe.sora.langs.textmate.registry.provider.FileResolver
import org.eclipse.tm4e.core.grammar.IStateStack
import java.io.File
import java.io.InputStream
import kotlin.test.Test
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** Grammars are registered with sora on demand, with the grammars they include. */
class TextMateBootstrapTest {
    private val assets = File("src/main/assets")

    init {
        TextMateBootstrap.initialize(object : FileResolver {
            override fun resolveStreamByPath(path: String): InputStream? = File(assets, path).takeIf { it.isFile }?.inputStream()
        })
    }

    @Test
    fun markdownCodeBlocksAreColoredWithLanguagesLoadedOnDemand() {
        val registry = GrammarRegistry.getInstance()
        assertNull(registry.findGrammar("source.rust"), "nothing is loaded before a file needs it")
        TextMateBootstrap.ensureLanguage("text.html.markdown")
        val markdown = assertNotNull(registry.findGrammar("text.html.markdown"))
        val lines = listOf("```lua", "print(1) -- lua comment", "```", "```diff", "+added", "```")
        var state: IStateStack? = null
        val scopes = lines.map { line ->
            val result = markdown.tokenizeLine(line, state, null)
            state = result.ruleStack
            result.tokens.flatMap { it.scopes }
        }
        assertTrue(scopes[1].any { it.startsWith("comment") }, scopes[1].toString())
        assertTrue(scopes[4].any { it.startsWith("markup.inserted") }, scopes[4].toString())
    }

    @Test
    fun aLanguageBringsTheGrammarsItIncludes() {
        TextMateBootstrap.ensureLanguage("source.cpp")
        assertNotNull(GrammarRegistry.getInstance().findGrammar("source.cpp"))
        assertNotNull(GrammarRegistry.getInstance().findGrammar("source.cpp.embedded.macro"))
        // Loading again does nothing.
        TextMateBootstrap.ensureLanguage("source.cpp")
    }
}
