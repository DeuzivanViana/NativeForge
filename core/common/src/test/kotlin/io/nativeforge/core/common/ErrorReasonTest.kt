package io.nativeforge.core.common

import java.io.IOException
import kotlin.test.Test
import kotlin.test.assertEquals

/** The user reads "Could not import X: <reason>", so the reason must never be "null". */
class ErrorReasonTest {
    @Test
    fun `an error with a message gives its message`() {
        assertEquals("disk full", IOException("disk full", IllegalStateException("inner")).reason)
    }

    @Test
    fun `an error without a message gives the one of what caused it`() {
        val error = ExceptionInInitializerError(IllegalArgumentException("bad pattern"))
        assertEquals(null, error.message)
        assertEquals("bad pattern", error.reason)
    }

    @Test
    fun `an error with no message anywhere gives its type`() {
        assertEquals("NullPointerException", NullPointerException().reason)
        assertEquals("StackOverflowError", RuntimeException(null, StackOverflowError()).reason)
    }
}
