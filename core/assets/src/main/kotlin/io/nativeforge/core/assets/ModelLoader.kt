package io.nativeforge.core.assets

import java.io.File

/** Reads 3D model files, with their materials, into a [Mesh]. */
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

    /** Largest encoded image of a model, and largest material file. */
    const val MAX_TEXTURE_BYTES = 64L * 1024 * 1024

    fun load(file: File): Mesh = when (file.extension.lowercase()) {
        "obj" -> ObjParser.parse(
            String(readLimited(file), Charsets.UTF_8),
            readMaterials = { name -> findFile(file, name)?.let { String(readLimited(it, MAX_TEXTURE_BYTES), Charsets.UTF_8) } },
            findTexture = { name -> textureFile(file, name) },
        )
        "stl" -> StlParser.parse(readLimited(file))
        "ply" -> PlyParser.parse(readLimited(file)) { name -> textureFile(file, name) }
        "glb" -> GltfParser.parseGlb(readLimited(file)) { name -> textureFile(file, name) }
        "gltf" -> GltfParser.parseGltf(
            String(readLimited(file), Charsets.UTF_8),
            readUri = { uri -> readLimited(externalBuffer(file, uri)) },
            findTexture = { name -> textureFile(file, name) },
        )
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
        val count = mesh.vertexCount
        require(mesh.positions.size % 3 == 0 && mesh.normals.size == mesh.positions.size) { "Damaged model: vertex data does not line up" }
        require(mesh.texCoords == null || mesh.texCoords.size == count * 2) { "Damaged model: texture coordinates do not line up" }
        require(mesh.colors == null || mesh.colors.size == count * 4) { "Damaged model: vertex colors do not line up" }
        require(count <= MAX_VERTICES) { "The model has $count vertices; the viewer shows up to $MAX_VERTICES" }
        require(mesh.indices.size % 3 == 0) { "Damaged model: an incomplete triangle" }
        for (index in mesh.indices) require(index in 0 until count) { "Damaged model: a triangle uses vertex $index of $count" }
        for (part in mesh.parts) {
            require(part.firstIndex >= 0 && part.indexCount >= 0 && part.firstIndex.toLong() + part.indexCount <= mesh.indices.size) { "Damaged model: part ${part.name}" }
            require(part.material in mesh.materials.indices) { "Damaged model: missing material ${part.material}" }
        }
        for (material in mesh.materials) {
            require(material.maps.all { it.texture in mesh.textures.indices }) { "Damaged model: missing texture in ${material.name}" }
        }
    }

    /**
     * The file a glTF buffer [uri] names: a regular file in the model's folder or below it.
     * Absolute paths, `..` that leave the folder, links that point elsewhere and device files
     * are refused, so a model cannot make the viewer read other files of the app or the phone.
     */
    fun externalBuffer(model: File, uri: String): File {
        require(!uri.contains(':') && !uri.startsWith("/") && '\u0000' !in uri) { "glTF buffer outside the model's folder: $uri" }
        val folder = folderOf(model)
        val target = File(folder, uri).canonicalFile
        require(target.path.startsWith(folder.path + File.separator)) { "glTF buffer outside the model's folder: $uri" }
        require(target.isFile) { "Missing glTF buffer: $uri" }
        return target
    }

    /**
     * A material or image file named by a model, under the rules of [externalBuffer]. Exporters
     * often write paths of the computer that made the model (`C:\work\Wood.PNG`), so the bare
     * file name is also looked for next to the model and in its usual texture folders, in any
     * case. Null when it is not there.
     */
    fun findFile(model: File, path: String): File? {
        val relative = path.replace('\\', '/')
        runCatching { return externalBuffer(model, relative) }
        val name = relative.substringAfterLast('/')
        if (name.isEmpty()) return null
        val folder = folderOf(model)
        for (place in TEXTURE_FOLDERS) {
            val match = File(folder, place).list()?.firstOrNull { it.equals(name, ignoreCase = true) } ?: continue
            runCatching { return externalBuffer(model, if (place.isEmpty()) match else "$place/$match") }
        }
        return null
    }

    private fun textureFile(model: File, name: String): TextureSource? =
        findFile(model, name)?.let { file -> TextureSource(file.name) { readLimited(file, MAX_TEXTURE_BYTES) } }

    private fun folderOf(model: File): File = (model.absoluteFile.parentFile ?: File(".")).canonicalFile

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

    private val TEXTURE_FOLDERS = listOf("", "textures", "Textures", "texture", "images", "maps", "materials")
}

/** Images of a model by the name it gives them: each one once, and the ones that are missing. */
internal class TextureTable(private val find: (String) -> TextureSource?) {
    val sources = ArrayList<TextureSource>()
    val missing = LinkedHashSet<String>()
    private val known = HashMap<String, Int?>()

    /** Number of the image in [sources], or null when it is missing. */
    fun add(name: String): Int? = known.getOrPut(name) {
        val source = find(name)
        if (source == null) { missing += name; null } else { sources += source; sources.size - 1 }
    }
}
