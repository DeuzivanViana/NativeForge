package io.nativeforge.core.assets

import java.io.File
import kotlin.math.sqrt

/**
 * A triangle mesh ready for drawing: positions and normals per vertex (xyz), and
 * triangle indices. Models are flattened into one mesh (node transforms applied).
 */
class Mesh(
    val positions: FloatArray,
    val normals: FloatArray,
    val indices: IntArray,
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
        fun of(positions: FloatArray, indices: IntArray, normals: FloatArray? = null): Mesh {
            val n = if (normals != null && normals.size == positions.size) normals else computeNormals(positions, indices)
            return Mesh(positions, n, indices)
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
                for (v in intArrayOf(a, b, c)) { normals[v] += nx; normals[v + 1] += ny; normals[v + 2] += nz }
            }
            for (i in normals.indices step 3) {
                val len = sqrt(normals[i] * normals[i] + normals[i + 1] * normals[i + 1] + normals[i + 2] * normals[i + 2])
                if (len > 1e-12f) { normals[i] /= len; normals[i + 1] /= len; normals[i + 2] /= len } else normals[i + 1] = 1f
            }
            return normals
        }
    }
}

/** Reads 3D model files into a [Mesh]. */
object ModelLoader {
    /** Upper bound that keeps the viewer responsive on phones. */
    const val MAX_TRIANGLES = 2_000_000

    /** Most vertices a model may have (a triangle soup of [MAX_TRIANGLES] has three per triangle). */
    const val MAX_VERTICES = MAX_TRIANGLES * 3

    /**
     * Largest model file read, and largest external glTF buffer. Files come from projects that
     * may have been cloned from anywhere; this keeps a huge or endless file (a device file such
     * as `/dev/zero` behind a glTF buffer URI) from exhausting the app's memory.
     */
    const val MAX_FILE_BYTES = 256L * 1024 * 1024

    fun load(file: File): Mesh = when (file.extension.lowercase()) {
        "obj" -> ObjParser.parse(String(readLimited(file), Charsets.UTF_8))
        "stl" -> StlParser.parse(readLimited(file))
        "ply" -> PlyParser.parse(readLimited(file))
        "glb" -> GltfParser.parseGlb(readLimited(file))
        "gltf" -> GltfParser.parseGltf(String(readLimited(file), Charsets.UTF_8)) { uri -> readLimited(externalBuffer(file, uri)) }
        else -> throw IllegalArgumentException("Unsupported model format: .${file.extension}")
    }.also { mesh ->
        require(mesh.triangleCount <= MAX_TRIANGLES) { "The model has ${mesh.triangleCount} triangles; the viewer shows up to $MAX_TRIANGLES" }
        validate(mesh)
    }

    /**
     * Checks that every index names an existing vertex. The viewer hands the indices to OpenGL
     * ES, which has no bounds checks: an index past the vertex buffer reads GPU memory out of
     * bounds and can take the whole app down in the driver.
     */
    fun validate(mesh: Mesh) {
        require(mesh.positions.size % 3 == 0 && mesh.normals.size == mesh.positions.size) { "Damaged model: vertex data does not line up" }
        require(mesh.vertexCount <= MAX_VERTICES) { "The model has ${mesh.vertexCount} vertices; the viewer shows up to $MAX_VERTICES" }
        require(mesh.indices.size % 3 == 0) { "Damaged model: an incomplete triangle" }
        val count = mesh.vertexCount
        for (index in mesh.indices) require(index in 0 until count) { "Damaged model: a triangle uses vertex $index of $count" }
    }

    /**
     * The file a glTF buffer [uri] names: a regular file in the model's folder or below it.
     * Absolute paths, `..` that leave the folder, links that point elsewhere and device files
     * are refused, so a model cannot make the viewer read other files of the app or the phone.
     */
    fun externalBuffer(model: File, uri: String): File {
        require(!uri.contains(':') && !uri.startsWith("/") && '\u0000' !in uri) { "glTF buffer outside the model's folder: $uri" }
        val folder = (model.absoluteFile.parentFile ?: File(".")).canonicalFile
        val target = File(folder, uri).canonicalFile
        require(target.path.startsWith(folder.path + File.separator)) { "glTF buffer outside the model's folder: $uri" }
        require(target.isFile) { "Missing glTF buffer: $uri" }
        return target
    }

    /** Reads a regular file of at most [MAX_FILE_BYTES]. */
    fun readLimited(file: File, limit: Long = MAX_FILE_BYTES): ByteArray {
        require(file.isFile) { "Not a regular file: ${file.name}" }
        val length = file.length()
        require(length <= limit) { "${file.name} is ${length shr 20} MB; the viewer reads files up to ${limit shr 20} MB" }
        val bytes = file.inputStream().use { input ->
            val out = java.io.ByteArrayOutputStream(length.toInt().coerceAtLeast(32))
            val buffer = ByteArray(64 * 1024)
            var total = 0L
            while (true) {
                val read = input.read(buffer)
                if (read < 0) break
                total += read
                require(total <= limit) { "${file.name} is larger than ${limit shr 20} MB" }
                out.write(buffer, 0, read)
            }
            out.toByteArray()
        }
        return bytes
    }
}
