package io.nativeforge.feature.editor.highlight

import kotlin.test.Test
import kotlin.test.assertEquals

/** A line that is cut off or fails must not take the colors of the lines after it. */
class SteadyTokenizerTest {
    private var now = 0L

    /** Sums line numbers as its state; [run] decides what each attempt at a line does. */
    private inner class Fake(val run: (line: Int, attempt: Int) -> String) : LineTokenizer<Int, String> {
        val attempts = HashMap<Int, Int>()
        override val initialState: Int? = null
        override fun tokenize(line: Int, state: Int?): Tokenized<Int, String> {
            val attempt = attempts.merge(line, 1, Int::plus)!!
            return when (val result = run(line, attempt)) {
                "cut" -> { now += LIMIT; Tokenized(-1, "half") }
                else -> { now += 1; Tokenized((state ?: 0) + line, result) }
            }
        }
        override fun stateEquals(a: Int?, b: Int?) = a == b
    }

    private fun colors(fake: Fake): List<String> {
        val steady = SteadyTokenizer(fake, limitNanos = LIMIT, plain = { "plain" }, onFailure = { _, _ -> }, clock = { now })
        var state: Int? = steady.initialState
        return (0..3).map { line -> steady.tokenize(line, state).also { state = it.state }.let { "${it.spans}:${it.state}" } }
    }

    @Test
    fun aLineCutOffWhileTheGrammarLoadsIsDoneAgain() {
        val fake = Fake { line, attempt -> if (line == 1 && attempt < 3) "cut" else "ok" }
        assertEquals(listOf("ok:0", "ok:1", "ok:3", "ok:6"), colors(fake))
        assertEquals(3, fake.attempts[1])
    }

    @Test
    fun aLineThatIsAlwaysTooSlowIsPlainAndKeepsTheState() {
        val fake = Fake { line, _ -> if (line == 1) "cut" else "ok" }
        assertEquals(listOf("ok:0", "plain:0", "ok:2", "ok:5"), colors(fake))
    }

    @Test
    fun aLineThatFailsIsPlainAndTheOthersKeepTheirColors() {
        val fake = Fake { line, _ -> if (line == 2) throw IllegalStateException("bad rule") else "ok" }
        assertEquals(listOf("ok:0", "ok:1", "plain:1", "ok:4"), colors(fake))
    }

    @Test
    fun aRuleThatRecursesTooDeepOnlyCostsItsLine() {
        val fake = Fake { line, _ -> if (line == 2) throw StackOverflowError() else "ok" }
        assertEquals("ok:4", colors(fake).last())
    }

    private companion object {
        const val LIMIT = 100L
    }
}
