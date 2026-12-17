package io.nativeforge.feature.editor

import com.google.gson.JsonElement
import com.google.gson.JsonParser
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class GrammarDependenciesTest {
    private val assets = File("src/main/assets")

    @Test
    fun dependenciesMatchWhatEachGrammarIncludesAndEmbeds() {
        val languages = JsonParser.parseString(File(assets, "textmate/languages.json").readText())
            .asJsonObject.getAsJsonArray("languages").map { it.asJsonObject }
        val scopeOfName = languages.associate { it["name"].asString to it["scopeName"].asString }
        val registered = scopeOfName.values.toSet()
        val failures = languages.mapNotNull { language ->
            val scope = language["scopeName"].asString
            val includes = mutableSetOf<String>()
            externalIncludes(JsonParser.parseString(File(assets, language["grammar"].asString).readText()), includes)
            val embedded = language["embeddedLanguages"]?.asJsonObject?.entrySet()
                ?.map { scopeOfName.getValue(it.value.asString) }.orEmpty()
            // Scopes no bundled grammar provides (inline assembly in C) are left out.
            val expected = (includes.filter { it in registered } + embedded).toSet() - scope
            val actual = GrammarDependencies.of(scope)
            if (actual == expected) null else "$scope: expected $expected, declared $actual"
        }
        assertTrue(failures.isEmpty(), failures.joinToString("\n"))
    }

    @Test
    fun loadOrderPutsDependenciesFirstAndEachScopeOnce() {
        val order = GrammarDependencies.loadOrder("text.html.markdown")
        assertEquals("text.html.markdown", order.last())
        assertEquals(order.size, order.toSet().size)
        assertTrue(order.indexOf("source.css") < order.indexOf("text.html.basic"))
        assertTrue(order.indexOf("source.c") < order.indexOf("source.lua"))
        assertTrue("source.cpp.embedded.macro" in order)
    }

    @Test
    fun loadOrderSurvivesCyclesAndLoadsOnlyWhatIsNeeded() {
        // The C++ grammar and its macro grammar include each other.
        assertEquals(listOf("source.glsl", "source.cpp.embedded.macro", "source.cpp"), GrammarDependencies.loadOrder("source.cpp"))
        assertEquals(listOf("source.c"), GrammarDependencies.loadOrder("source.c"))
        assertEquals(listOf("source.c", "source.lua"), GrammarDependencies.loadOrder("source.lua"))
    }

    private fun externalIncludes(node: JsonElement, into: MutableSet<String>) {
        when {
            node.isJsonObject -> node.asJsonObject.entrySet().forEach { (key, value) ->
                if (key == "include" && value.isJsonPrimitive) {
                    val target = value.asString.substringBefore('#')
                    if (target.isNotEmpty() && target != "\$self" && target != "\$base") into += target
                } else {
                    externalIncludes(value, into)
                }
            }
            node.isJsonArray -> node.asJsonArray.forEach { externalIncludes(it, into) }
        }
    }
}
