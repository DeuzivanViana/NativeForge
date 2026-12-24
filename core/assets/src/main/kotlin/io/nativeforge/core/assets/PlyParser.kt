package io.nativeforge.core.assets

import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * ASCII and binary little-endian PLY with polygon faces. Vertices may have normals, colors and
 * texture coordinates; faces may have a coordinate per corner (`texcoord`, as MeshLab writes),
 * and a `TextureFile` comment names the image.
 */
object PlyParser {
    private class Property(val name: String, val type: String, val countType: String? = null)

    private class Header(val ascii: Boolean, val vertexCount: Int, val faceCount: Int, val vertex: List<Property>, val face: List<Property>, val texture: String?)

    fun parse(bytes: ByteArray, findTexture: (String) -> TextureSource? = { null }): Mesh {
        val headerEnd = indexOf(bytes, "end_header".toByteArray()).also { require(it >= 0) { "Not a PLY file" } }
        var bodyStart = headerEnd + "end_header".length
        while (bodyStart < bytes.size && bytes[bodyStart] != '\n'.code.toByte()) bodyStart++
        val header = readHeader(String(bytes, 0, headerEnd, Charsets.UTF_8).lines())
        return Body(header, if (header.ascii) AsciiValues(bytes, bodyStart) else BinaryValues(bytes, minOf(bodyStart + 1, bytes.size))).read(findTexture)
    }

    private fun readHeader(lines: List<String>): Header {
        var format = "ascii"
        var vertexCount = 0
        var faceCount = 0
        var texture: String? = null
        val vertex = mutableListOf<Property>()
        val face = mutableListOf<Property>()
        var current = ""
        for (line in lines) {
            val p = line.trim().split(WHITESPACE)
            when (p[0]) {
                "format" -> format = p.getOrElse(1) { "ascii" }
                "comment" -> if (p.getOrNull(1) == "TextureFile") texture = line.substringAfter("TextureFile").trim()
                "element" -> {
                    current = p[1]
                    if (current == "vertex") vertexCount = p[2].toInt() else if (current == "face") faceCount = p[2].toInt()
                }
                "property" -> {
                    val property = if (p[1] == "list") Property(p[4], p[3], p[2]) else Property(p[2], p[1])
                    if (current == "vertex") vertex += property else if (current == "face") face += property
                }
            }
        }
        require(format == "ascii" || format == "binary_little_endian") { "Big-endian PLY files are not supported" }
        require(vertexCount in 0..ModelLoader.MAX_VERTICES) { "The model has $vertexCount vertices; the viewer shows up to ${ModelLoader.MAX_VERTICES}" }
        require(faceCount in 0..ModelLoader.MAX_TRIANGLES) { "The model has $faceCount faces; the viewer shows up to ${ModelLoader.MAX_TRIANGLES}" }
        require(vertex.none { it.countType != null }) { "PLY files with lists per vertex are not supported" }
        return Header(format == "ascii", vertexCount, faceCount, vertex, face, texture)
    }

    private class Body(private val header: Header, private val values: Values) {
        private val names = header.vertex.map { it.name }
        private val hasNormals = "nx" in names
        private val hasColors = "red" in names || "r" in names
        private val hasUv = names.any { it in U_NAMES } && names.any { it in V_NAMES }
        private val wedgeUv = header.face.any { it.name == "texcoord" && it.countType != null }

        private val positions = FloatArray(header.vertexCount * 3)
        private val normals = FloatArray(if (hasNormals) header.vertexCount * 3 else 0)
        private val colors = ByteArray(if (hasColors) header.vertexCount * 4 else 0) { -1 }
        private val texCoords = FloatArray(if (hasUv) header.vertexCount * 2 else 0)
        private val indices = IntList()

        /** Texture coordinates of each corner in [indices], when the faces carry them. */
        private val cornerUv = FloatList()

        fun read(findTexture: (String) -> TextureSource?): Mesh {
            readVertices()
            repeat(header.faceCount) { readFace() }
            var mesh = Mesh.of(
                positions, indices.toArray(), normals.takeIf { hasNormals }, texCoords.takeIf { hasUv }, colors.takeIf { hasColors },
            )
            if (wedgeUv) mesh = splitCorners(mesh)
            val texture = header.texture?.takeIf { mesh.texCoords != null } ?: return mesh
            val source = findTexture(texture)
            val base = if (hasColors) Material.VERTEX_COLORS else Material(roughness = 0.8f)
            return Mesh(
                mesh.positions, mesh.normals, mesh.indices, mesh.texCoords,
                // MeshLab writes the texture's average as vertex colors too: the image wins.
                colors = mesh.colors.takeIf { source == null },
                materials = listOf(base.copy(baseColorMap = source?.let { TextureRef(0) })),
                textures = listOfNotNull(source),
                missingTextures = if (source == null) listOf(texture) else emptyList(),
            )
        }

        private fun readVertices() {
            // Where each value goes, decided once: this loop runs millions of times.
            val slots = IntArray(names.size) { slotOf(names[it]) }
            val colorScale = FloatArray(names.size) { if (header.vertex[it].type.startsWith("float") || header.vertex[it].type.startsWith("double")) 255f else 1f }
            val types = header.vertex.map { it.type }
            for (v in 0 until header.vertexCount) {
                for (i in slots.indices) {
                    val value = values.next(types[i]).toFloat()
                    when (val slot = slots[i]) {
                        in 0..2 -> positions[v * 3 + slot] = value
                        in 3..5 -> if (hasNormals) normals[v * 3 + slot - 3] = value
                        in 6..9 -> if (hasColors) colors[v * 4 + slot - 6] = (value * colorScale[i]).toInt().coerceIn(0, 255).toByte()
                        10 -> if (hasUv) texCoords[v * 2] = value
                        11 -> if (hasUv) texCoords[v * 2 + 1] = 1 - value
                    }
                }
            }
        }

        private fun slotOf(name: String): Int = when (name) {
            "x" -> 0; "y" -> 1; "z" -> 2
            "nx" -> 3; "ny" -> 4; "nz" -> 5
            "red", "r" -> 6; "green", "g" -> 7; "blue", "b" -> 8; "alpha", "a" -> 9
            in U_NAMES -> 10
            in V_NAMES -> 11
            else -> -1
        }

        private fun readFace() {
            var corners = IntArray(0)
            var uv = FloatArray(0)
            for (property in header.face) {
                if (property.countType == null) { values.next(property.type); continue }
                val count = values.next(property.countType).toInt()
                // Polygons in real files have a handful of corners; a huge count is a damaged file.
                require(count in 0..MAX_FACE_CORNERS) { "Damaged PLY file: a face with $count corners" }
                when {
                    property.name.startsWith("vertex_ind") -> corners = IntArray(count) { values.next(property.type).toInt() }
                    property.name == "texcoord" -> uv = FloatArray(count) { values.next(property.type).toFloat() }
                    else -> repeat(count) { values.next(property.type) }
                }
            }
            for (i in 1 until corners.size - 1) {
                for (corner in intArrayOf(0, i, i + 1)) {
                    indices += corners[corner]
                    if (wedgeUv) {
                        cornerUv += uv.getOrElse(corner * 2) { 0f }
                        cornerUv += 1 - uv.getOrElse(corner * 2 + 1) { 0f }
                    }
                }
            }
            require(indices.size / 3 <= ModelLoader.MAX_TRIANGLES) { "The model has more than ${ModelLoader.MAX_TRIANGLES} triangles" }
        }

        /** One vertex per triangle corner, so that each corner can have its own texture coordinates. */
        private fun splitCorners(mesh: Mesh): Mesh {
            val from = mesh.indices
            for (index in from) require(index in 0 until mesh.vertexCount) { "Damaged PLY file: vertex $index of ${mesh.vertexCount}" }
            return Mesh(
                positions = FloatArray(from.size * 3) { mesh.positions[from[it / 3] * 3 + it % 3] },
                normals = FloatArray(from.size * 3) { mesh.normals[from[it / 3] * 3 + it % 3] },
                indices = IntArray(from.size) { it },
                texCoords = cornerUv.toArray(),
                colors = mesh.colors?.let { colors -> ByteArray(from.size * 4) { colors[from[it / 4] * 4 + it % 4] } },
            )
        }
    }

    /** The numbers of the body, one after the other. */
    private interface Values { fun next(type: String): Double }

    private class AsciiValues(private val bytes: ByteArray, private var at: Int) : Values {
        override fun next(type: String): Double {
            while (at < bytes.size && bytes[at] <= SPACE) at++
            val start = at
            while (at < bytes.size && bytes[at] > SPACE) at++
            require(at > start) { "Damaged PLY file: it ends too early" }
            return String(bytes, start, at - start, Charsets.US_ASCII).toDouble()
        }
    }

    private class BinaryValues(bytes: ByteArray, start: Int) : Values {
        private val buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).apply { position(start) }

        override fun next(type: String): Double = when (type) {
            "char", "int8" -> buffer.get().toDouble()
            "uchar", "uint8" -> (buffer.get().toInt() and 0xFF).toDouble()
            "short", "int16" -> buffer.short.toDouble()
            "ushort", "uint16" -> (buffer.short.toInt() and 0xFFFF).toDouble()
            "int", "int32" -> buffer.int.toDouble()
            "uint", "uint32" -> (buffer.int.toLong() and 0xFFFFFFFFL).toDouble()
            "float", "float32" -> buffer.float.toDouble()
            "double", "float64" -> buffer.double
            else -> throw IllegalArgumentException("Unknown PLY type $type")
        }
    }

    private fun indexOf(data: ByteArray, pattern: ByteArray): Int {
        outer@ for (i in 0..data.size - pattern.size) {
            for (j in pattern.indices) if (data[i + j] != pattern[j]) continue@outer
            return i
        }
        return -1
    }

    private const val MAX_FACE_CORNERS = 1024
    private const val SPACE = ' '.code.toByte()
    private val WHITESPACE = Regex("\\s+")
    private val U_NAMES = setOf("s", "u", "texture_u", "s0")
    private val V_NAMES = setOf("t", "v", "texture_v", "t0")
}
