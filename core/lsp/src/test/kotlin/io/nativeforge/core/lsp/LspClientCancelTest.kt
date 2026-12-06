package io.nativeforge.core.lsp

import java.io.ByteArrayOutputStream
import java.io.PipedInputStream
import java.io.PipedOutputStream
import kotlin.test.Test
import kotlin.test.assertTrue

class LspClientCancelTest {

    @Test
    fun `cancelling a completion cancels the request at the server`() {
        val fromServer = PipedOutputStream()
        val toServer = ByteArrayOutputStream()
        val connection = JsonRpcConnection(PipedInputStream(fromServer), toServer).start()
        val client = LspClient(connection)

        val completion = client.completion("file:///a.c", Position(0, 3))
        completion.cancel(true)

        val sent = toServer.toString(Charsets.UTF_8)
        assertTrue("textDocument/completion" in sent, sent)
        assertTrue("\$/cancelRequest" in sent, "an outdated completion is cancelled at clangd: $sent")
        fromServer.close()
    }
}
