package io.nativeforge.feature.assets.model

import android.opengl.GLES30
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Lines drawn around the model: the floor grid with its axes, and the bounding box. */
internal class GuideLines(private val vertexCount: Int, points: FloatArray, colors: FloatArray) {
    private val vertexArray = IntArray(1).also { GLES30.glGenVertexArrays(1, it, 0) }[0]
    private val buffers = IntArray(2).also { GLES30.glGenBuffers(2, it, 0) }

    init {
        GLES30.glBindVertexArray(vertexArray)
        attribute(buffers[0], Attributes.POSITION, points, 3)
        attribute(buffers[1], Attributes.COLOR, colors, 4)
        GLES30.glBindVertexArray(0)
    }

    private fun attribute(buffer: Int, number: Int, values: FloatArray, components: Int) {
        val data = ByteBuffer.allocateDirect(values.size * 4).order(ByteOrder.nativeOrder())
        data.asFloatBuffer().put(values)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, buffer)
        GLES30.glBufferData(GLES30.GL_ARRAY_BUFFER, values.size * 4, data, GLES30.GL_STATIC_DRAW)
        GLES30.glEnableVertexAttribArray(number)
        GLES30.glVertexAttribPointer(number, components, GLES30.GL_FLOAT, false, 0, 0)
    }

    fun draw() {
        GLES30.glBindVertexArray(vertexArray)
        GLES30.glDrawArrays(GLES30.GL_LINES, 0, vertexCount)
        GLES30.glBindVertexArray(0)
    }

    fun delete() {
        GLES30.glDeleteVertexArrays(1, intArrayOf(vertexArray), 0)
        GLES30.glDeleteBuffers(2, buffers, 0)
    }

    private class Builder {
        val points = ArrayList<Float>()
        val colors = ArrayList<Float>()

        fun line(a: FloatArray, b: FloatArray, color: FloatArray) {
            points += a.asList(); colors += color.asList()
            points += b.asList(); colors += color.asList()
        }

        fun build() = GuideLines(points.size / 3, points.toFloatArray(), colors.toFloatArray())
    }

    companion object {
        /** Floor at height [y] with squares of side [step]; X in red and Z in blue through the middle. */
        fun grid(y: Float, step: Float): GuideLines = Builder().apply {
            val count = (GRID_HALF / step).toInt().coerceIn(1, 100)
            val end = count * step
            val plain = floatArrayOf(0.5f, 0.5f, 0.5f, 0.35f)
            for (i in -count..count) {
                val at = i * step
                line(floatArrayOf(-end, y, at), floatArrayOf(end, y, at), if (i == 0) floatArrayOf(0.9f, 0.25f, 0.25f, 0.9f) else plain)
                line(floatArrayOf(at, y, -end), floatArrayOf(at, y, end), if (i == 0) floatArrayOf(0.25f, 0.45f, 0.95f, 0.9f) else plain)
            }
        }.build()

        /** The twelve edges of a box centered on the origin. */
        fun box(halfX: Float, halfY: Float, halfZ: Float): GuideLines = Builder().apply {
            val color = floatArrayOf(1f, 0.72f, 0.2f, 0.9f)
            fun corner(bits: Int) = floatArrayOf(
                if (bits and 1 == 0) -halfX else halfX, if (bits and 2 == 0) -halfY else halfY, if (bits and 4 == 0) -halfZ else halfZ,
            )
            for (from in 0..7) for (axis in intArrayOf(1, 2, 4)) if (from and axis == 0) line(corner(from), corner(from or axis), color)
        }.build()

        private const val GRID_HALF = 1f
    }
}
