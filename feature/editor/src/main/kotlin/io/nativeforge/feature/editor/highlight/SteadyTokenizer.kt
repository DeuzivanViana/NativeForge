package io.nativeforge.feature.editor.highlight

/**
 * Keeps one bad line from taking the colors of the rest of the file.
 *
 * Sora stops a line after two seconds and returns the state it had reached: with half of, say, a
 * string or a call read, every line below is then colored as the inside of it, to the end of the
 * file. The grammar's expressions are compiled the first time a rule is used, so on a slow or
 * busy phone the first file opened after the app starts can hit that limit on ordinary lines.
 * What was compiled stays, so doing the line again gets further each time.
 *
 * A line that is still too slow after [ATTEMPTS], or that fails, is shown plain and passes on the
 * state it started from.
 */
internal class SteadyTokenizer<S, T>(
    private val tokenizer: LineTokenizer<S, T>,
    private val limitNanos: Long,
    private val plain: () -> T,
    private val onFailure: (line: Int, error: Throwable?) -> Unit,
    private val clock: () -> Long = System::nanoTime,
) : LineTokenizer<S, T> by tokenizer {

    override fun tokenize(line: Int, state: S?): Tokenized<S, T> {
        try {
            repeat(ATTEMPTS) {
                val start = clock()
                val result = tokenizer.tokenize(line, state)
                if (clock() - start < limitNanos) return result
            }
            onFailure(line, null)
        } catch (e: Exception) {
            onFailure(line, e)
        } catch (e: StackOverflowError) {
            onFailure(line, e)
        }
        return Tokenized(state, plain())
    }

    companion object {
        const val ATTEMPTS = 5
    }
}
