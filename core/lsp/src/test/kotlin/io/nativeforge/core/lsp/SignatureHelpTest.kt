package io.nativeforge.core.lsp

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonNull
import java.io.ByteArrayOutputStream
import java.io.PipedInputStream
import java.io.PipedOutputStream
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class SignatureHelpTest {

    private fun decode(json: String): SignatureHelp? = LspDecoding.signatureHelp(Json.parseToJsonElement(json))

    @Test
    fun `parameters given as label offsets`() {
        val help = decode(
            """{"signatures":[{"label":"int add(int a, int b)","parameters":[{"label":[8,13]},{"label":[15,20]}],
               "documentation":{"kind":"plaintext","value":"Adds."}}],"activeSignature":0,"activeParameter":1}""",
        )!!
        val active = help.active!!
        assertEquals("int add(int a, int b)", active.label)
        assertEquals("Adds.", active.documentation)
        assertEquals(15 until 20, help.activeParameterRange())
        assertEquals("int b", active.label.substring(help.activeParameterRange()!!))
    }

    @Test
    fun `parameters given as strings are found in order in the label`() {
        val help = decode(
            """{"signatures":[{"label":"void swap(int x, int x)","parameters":[{"label":"int x"},{"label":"int x"}]}],
               "activeSignature":0,"activeParameter":1}""",
        )!!
        // The second "int x", not the first one again.
        assertEquals(17 until 22, help.activeParameterRange())
    }

    @Test
    fun `a signature's own active parameter wins over the global one`() {
        val help = decode(
            """{"signatures":[{"label":"f(a, b)","parameters":[{"label":[2,3]},{"label":[5,6]}],"activeParameter":0}],
               "activeSignature":0,"activeParameter":1}""",
        )!!
        assertEquals(2 until 3, help.activeParameterRange())
    }

    @Test
    fun `overloads report which one is shown`() {
        val help = decode(
            """{"signatures":[{"label":"f()","parameters":[]},{"label":"f(int a)","parameters":[{"label":[2,7]}]}],
               "activeSignature":1,"activeParameter":0}""",
        )!!
        assertEquals(2, help.signatures.size)
        assertEquals("f(int a)", help.active!!.label)
        assertEquals(2 until 7, help.activeParameterRange())
    }

    @Test
    fun `no parameter range past the last parameter or for a variadic tail`() {
        val help = decode("""{"signatures":[{"label":"g(int a)","parameters":[{"label":[2,7]}]}],"activeSignature":0,"activeParameter":3}""")!!
        assertNull(help.activeParameterRange())
    }

    @Test
    fun `missing or empty answers are no help`() {
        assertNull(LspDecoding.signatureHelp(JsonNull))
        assertNull(decode("""{"signatures":[]}"""))
        // An out of range active signature falls back to the first one.
        assertEquals("h()", decode("""{"signatures":[{"label":"h()"}],"activeSignature":5}""")!!.active!!.label)
    }

    @Test
    fun `the client asks for signature help at a position`() {
        val fromServer = PipedOutputStream()
        val toServer = ByteArrayOutputStream()
        val client = LspClient(JsonRpcConnection(PipedInputStream(fromServer), toServer).start())

        client.signatureHelp("file:///a.c", Position(2, 9)).cancel(true)

        val sent = toServer.toString(Charsets.UTF_8)
        assertTrue("textDocument/signatureHelp" in sent, sent)
        assertTrue("\"line\":2" in sent && "\"character\":9" in sent, sent)
        fromServer.close()
    }

    @Test
    fun `the client announces parameter offsets so labels can be highlighted`() {
        val fromServer = PipedOutputStream()
        val toServer = ByteArrayOutputStream()
        val client = LspClient(JsonRpcConnection(PipedInputStream(fromServer), toServer).start())

        client.initialize(java.io.File("/tmp/project")).cancel(true)

        val sent = toServer.toString(Charsets.UTF_8)
        assertTrue("\"signatureHelp\"" in sent && "\"labelOffsetSupport\":true" in sent, sent)
        assertTrue("\"references\"" in sent, sent)
        fromServer.close()
    }
}
