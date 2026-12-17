package io.nativeforge.feature.editor

import io.github.rosemoe.sora.langs.textmate.registry.GrammarRegistry
import io.github.rosemoe.sora.langs.textmate.registry.provider.FileResolver
import java.io.File
import java.io.InputStream
import kotlin.test.Test
import kotlin.test.assertNotNull
import kotlin.test.assertTrue

/**
 * The first editor opened in a fresh app process applies its theme before any grammar is loaded.
 * The first file it opens must still be colored, not only files opened after a project reopen.
 *
 * sora's registries are process-wide singletons, so this only proves something when the class
 * runs in its own JVM (`forkEvery = 1` in this module's build file).
 */
class TextMateThemeOrderTest {
    private val assets = File("src/main/assets")

    @Test
    fun aThemeAppliedBeforeAnyGrammarStillColorsTheFirstFile() {
        TextMateBootstrap.initialize(object : FileResolver {
            override fun resolveStreamByPath(path: String): InputStream? = File(assets, path).takeIf { it.isFile }?.inputStream()
        })
        TextMateBootstrap.applyTheme(EditorTheme.DEFAULT)
        TextMateBootstrap.ensureLanguage("source.c")

        val grammar = assertNotNull(GrammarRegistry.getInstance().findGrammar("source.c"))
        val tokens = grammar.tokenizeLine2("int main(void) { return 0; }").tokens
        // Each token is (start offset, metadata); the foreground color id sits in bits 15..23.
        val colors = tokens.filterIndexed { index, _ -> index % 2 == 1 }.map { (it ushr 15) and 0x1ff }.toSet()
        assertTrue(colors.size > 1, "every token has the default color: $colors")
    }
}
