package io.nativeforge.feature.assets.model

import android.opengl.GLES30
import io.nativeforge.core.assets.Mesh
import io.nativeforge.core.assets.MeshPart
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Attribute numbers shared by the shaders and the vertex arrays. */
internal object Attributes {
    const val POSITION = 0
    const val NORMAL = 1
    const val TEX_COORD = 2
    const val COLOR = 3
}

/** The buffers of a mesh. All calls belong to the GL thread. */
internal class GpuMesh(private val mesh: Mesh) {
    private val vertexArray: Int
    private val triangles: Int
    private var edges = 0

    init {
        vertexArray = IntArray(1).also { GLES30.glGenVertexArrays(1, it, 0) }[0]
        GLES30.glBindVertexArray(vertexArray)
        attribute(Attributes.POSITION, mesh.positions, 3)
        attribute(Attributes.NORMAL, mesh.normals, 3)
        mesh.texCoords?.let { attribute(Attributes.TEX_COORD, it, 2) }
        val colors = mesh.colors
        if (colors != null) {
            GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, newBuffer())
            upload(GLES30.GL_ARRAY_BUFFER, colors.size, 1) { staging, from, count -> staging.put(colors, from, count) }
            GLES30.glEnableVertexAttribArray(Attributes.COLOR)
            GLES30.glVertexAttribPointer(Attributes.COLOR, 4, GLES30.GL_UNSIGNED_BYTE, true, 0, 0)
        } else {
            GLES30.glVertexAttrib4f(Attributes.COLOR, 1f, 1f, 1f, 1f)
        }
        triangles = newBuffer()
        GLES30.glBindBuffer(GLES30.GL_ELEMENT_ARRAY_BUFFER, triangles)
        upload(GLES30.GL_ELEMENT_ARRAY_BUFFER, mesh.indices.size, 4) { staging, from, count -> staging.asIntBuffer().put(mesh.indices, from, count) }
        GLES30.glBindVertexArray(0)
    }

    private fun attribute(number: Int, values: FloatArray, components: Int) {
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, newBuffer())
        upload(GLES30.GL_ARRAY_BUFFER, values.size, 4) { staging, from, count -> staging.asFloatBuffer().put(values, from, count) }
        GLES30.glEnableVertexAttribArray(number)
        GLES30.glVertexAttribPointer(number, components, GLES30.GL_FLOAT, false, 0, 0)
    }

    fun drawTriangles(parts: List<MeshPart>, each: (MeshPart) -> Unit) {
        GLES30.glBindVertexArray(vertexArray)
        GLES30.glVertexAttrib4f(Attributes.COLOR, 1f, 1f, 1f, 1f)
        GLES30.glBindBuffer(GLES30.GL_ELEMENT_ARRAY_BUFFER, triangles)
        for (part in parts) {
            each(part)
            GLES30.glDrawElements(GLES30.GL_TRIANGLES, part.indexCount, GLES30.GL_UNSIGNED_INT, part.firstIndex * 4)
        }
        GLES30.glBindVertexArray(0)
    }

    /** Edges of the triangles. Their buffer is made the first time: most models are never seen this way. */
    fun drawEdges(parts: List<MeshPart>) {
        GLES30.glBindVertexArray(vertexArray)
        // The edges have one color, whatever the vertices have.
        if (mesh.colors != null) GLES30.glDisableVertexAttribArray(Attributes.COLOR)
        GLES30.glVertexAttrib4f(Attributes.COLOR, 1f, 1f, 1f, 1f)
        if (edges == 0) {
            edges = newBuffer()
            GLES30.glBindBuffer(GLES30.GL_ELEMENT_ARRAY_BUFFER, edges)
            upload(GLES30.GL_ELEMENT_ARRAY_BUFFER, mesh.indices.size * 2, 4) { staging, from, count ->
                for (i in from until from + count) staging.putInt(mesh.indices[i / 6 * 3 + EDGE_CORNERS[i % 6]])
            }
        } else {
            GLES30.glBindBuffer(GLES30.GL_ELEMENT_ARRAY_BUFFER, edges)
        }
        for (part in parts) GLES30.glDrawElements(GLES30.GL_LINES, part.indexCount * 2, GLES30.GL_UNSIGNED_INT, part.firstIndex * 8)
        if (mesh.colors != null) GLES30.glEnableVertexAttribArray(Attributes.COLOR)
        GLES30.glBindVertexArray(0)
    }

    private fun newBuffer(): Int = IntArray(1).also { GLES30.glGenBuffers(1, it, 0) }[0]

    /** Fills the bound buffer in pieces: a large model does not need a second copy of itself in memory. */
    private fun upload(target: Int, count: Int, size: Int, fill: (staging: ByteBuffer, from: Int, count: Int) -> Unit) {
        GLES30.glBufferData(target, count * size, null, GLES30.GL_STATIC_DRAW)
        val piece = STAGING_BYTES / size
        val staging = ByteBuffer.allocateDirect(minOf(count, piece) * size).order(ByteOrder.nativeOrder())
        for (from in 0 until count step piece) {
            val n = minOf(piece, count - from)
            staging.clear()
            fill(staging, from, n)
            staging.position(0)
            GLES30.glBufferSubData(target, from * size, n * size, staging)
        }
    }

    private companion object {
        /** A multiple of every element size. */
        const val STAGING_BYTES = 1 shl 20
        val EDGE_CORNERS = intArrayOf(0, 1, 1, 2, 2, 0)
    }
}
