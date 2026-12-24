package io.nativeforge.core.assets

import java.nio.ByteBuffer
import java.nio.ByteOrder

/** STL in its binary or ASCII form. */
object StlParser {
    fun parse(bytes: ByteArray): Mesh = if (isAscii(bytes)) parseAscii(String(bytes, Charsets.US_ASCII)) else parseBinary(bytes)

    private fun isAscii(bytes: ByteArray): Boolean {
        if (bytes.size < 84) return true
        val head = String(bytes, 0, 5, Charsets.US_ASCII)
        if (head != "solid") return false
        // Some binary files also start with "solid": trust the triangle count when it matches the size.
        val count = ByteBuffer.wrap(bytes, 80, 4).order(ByteOrder.LITTLE_ENDIAN).int.toLong() and 0xFFFFFFFFL
        return 84 + count * 50 != bytes.size.toLong()
    }

    private fun parseBinary(bytes: ByteArray): Mesh {
        val buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        val count = (buffer.getInt(80).toLong() and 0xFFFFFFFFL).toInt()
        require(count in 0..ModelLoader.MAX_TRIANGLES && 84L + count * 50L <= bytes.size) { "Damaged STL file" }
        val positions = FloatArray(count * 9)
        for (t in 0 until count) {
            val base = 84 + t * 50
            for (i in 0 until 9) positions[t * 9 + i] = buffer.getFloat(base + 12 + i * 4)
        }
        // Every triangle has its own vertices, so the computed normals are the flat ones of the
        // faces. The ones in the file are redundant, and many programs write zeros.
        return Mesh.of(positions, IntArray(count * 3) { it })
    }

    private fun parseAscii(text: String): Mesh {
        val positions = FloatList()
        VERTEX.findAll(text).forEach { m ->
            for (i in 1..3) positions += m.groupValues[i].toFloatOrNull() ?: 0f
            require(positions.size / 3 <= ModelLoader.MAX_VERTICES) { "The model has more than ${ModelLoader.MAX_TRIANGLES} triangles" }
        }
        val p = positions.toArray()
        return Mesh.of(p, IntArray(p.size / 3) { it })
    }

    private val VERTEX = Regex("vertex\\s+(\\S+)\\s+(\\S+)\\s+(\\S+)")
}
