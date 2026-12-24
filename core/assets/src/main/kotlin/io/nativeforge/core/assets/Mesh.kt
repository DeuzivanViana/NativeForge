package io.nativeforge.core.assets

import kotlin.math.sqrt

/**
 * A triangle mesh ready for drawing: positions and normals per vertex (xyz), and triangle
 * indices. Models are flattened into one mesh (node transforms applied) whose [parts] are the
 * runs of triangles that share a material.
 */
class Mesh(
    val positions: FloatArray,
    val normals: FloatArray,
    val indices: IntArray,
    /** Texture coordinates (uv per vertex, v = 0 at the top of the image), or null. */
    val texCoords: FloatArray? = null,
    /** Vertex colors: 4 bytes each, sRGB red, green and blue, then alpha; or null. */
    val colors: ByteArray? = null,
    val materials: List<Material> = listOf(if (colors != null) Material.VERTEX_COLORS else Material.PLAIN),
    val parts: List<MeshPart> = listOf(MeshPart("", 0, indices.size, 0)),
    val textures: List<TextureSource> = emptyList(),
    /** Images the model names that are not next to it. */
    val missingTextures: List<String> = emptyList(),
) {
    val vertexCount: Int get() = positions.size / 3
    val triangleCount: Int get() = indices.size / 3

    /** Axis-aligned bounds: min xyz then max xyz. */
    fun bounds(): FloatArray {
        if (positions.isEmpty()) return floatArrayOf(0f, 0f, 0f, 0f, 0f, 0f)
        val b = floatArrayOf(Float.MAX_VALUE, Float.MAX_VALUE, Float.MAX_VALUE, -Float.MAX_VALUE, -Float.MAX_VALUE, -Float.MAX_VALUE)
        for (i in positions.indices step 3) {
            for (axis in 0..2) {
                val v = positions[i + axis]
                if (v < b[axis]) b[axis] = v
                if (v > b[axis + 3]) b[axis + 3] = v
            }
        }
        return b
    }

    companion object {
        /** Builds a mesh, computing smooth normals when [normals] is null or the wrong size. */
        fun of(positions: FloatArray, indices: IntArray, normals: FloatArray? = null, texCoords: FloatArray? = null, colors: ByteArray? = null): Mesh {
            val n = if (normals != null && normals.size == positions.size) normals else computeNormals(positions, indices)
            return Mesh(positions, n, indices, texCoords, colors)
        }

        fun computeNormals(positions: FloatArray, indices: IntArray): FloatArray {
            val normals = FloatArray(positions.size)
            for (t in 0 until indices.size / 3) {
                val a = indices[t * 3] * 3
                val b = indices[t * 3 + 1] * 3
                val c = indices[t * 3 + 2] * 3
                if (minOf(a, b, c) < 0 || maxOf(a, b, c) + 2 >= positions.size) continue
                val ux = positions[b] - positions[a]; val uy = positions[b + 1] - positions[a + 1]; val uz = positions[b + 2] - positions[a + 2]
                val vx = positions[c] - positions[a]; val vy = positions[c + 1] - positions[a + 1]; val vz = positions[c + 2] - positions[a + 2]
                val nx = uy * vz - uz * vy; val ny = uz * vx - ux * vz; val nz = ux * vy - uy * vx
                normals[a] += nx; normals[a + 1] += ny; normals[a + 2] += nz
                normals[b] += nx; normals[b + 1] += ny; normals[b + 2] += nz
                normals[c] += nx; normals[c + 1] += ny; normals[c + 2] += nz
            }
            for (i in normals.indices step 3) {
                val len = sqrt(normals[i] * normals[i] + normals[i + 1] * normals[i + 1] + normals[i + 2] * normals[i + 2])
                if (len > 1e-12f) { normals[i] /= len; normals[i + 1] /= len; normals[i + 2] /= len } else normals[i + 1] = 1f
            }
            return normals
        }
    }
}

/**
 * Collects the triangles of each part of a model. Parts beyond [MAX_PARTS] would each cost a
 * draw call and a line in the viewer, so models with more are grouped by material alone.
 */
internal class PartCollector {
    private class Group(val name: String, val material: Int) { val indices = IntList() }

    private val groups = LinkedHashMap<Pair<String, Int>, Group>()
    private var current: Group? = null
    var indexCount = 0
        private set

    /** The triangles added next belong to this part (continued when it already exists). */
    fun select(name: String, material: Int) {
        val group = current
        if (group != null && group.name == name && group.material == material) return
        current = groups.getOrPut(name to material) { Group(name, material) }
    }

    fun triangle(a: Int, b: Int, c: Int) {
        val indices = checkNotNull(current) { "No part selected" }.indices
        indices += a; indices += b; indices += c
        indexCount += 3
        require(indexCount / 3 <= ModelLoader.MAX_TRIANGLES) { "The model has more than ${ModelLoader.MAX_TRIANGLES} triangles" }
    }

    fun build(materials: List<Material>): Pair<IntArray, List<MeshPart>> {
        val all = IntArray(indexCount)
        val parts = ArrayList<MeshPart>()
        var at = 0
        fun append(name: String, material: Int, members: List<Group>) {
            val first = at
            for (group in members) { group.indices.copyInto(all, at); at += group.indices.size }
            if (at > first) parts += MeshPart(name, first, at - first, material)
        }
        val used = groups.values.filter { it.indices.size > 0 }
        if (used.size <= MAX_PARTS) {
            used.forEach { append(it.name, it.material, listOf(it)) }
        } else {
            used.groupBy { it.material }.forEach { (material, members) -> append(materials[material].name, material, members) }
        }
        return all to parts
    }

    companion object {
        const val MAX_PARTS = 256
    }
}
