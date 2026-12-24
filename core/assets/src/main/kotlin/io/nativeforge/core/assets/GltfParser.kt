package io.nativeforge.core.assets

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.contentOrNull
import kotlinx.serialization.json.floatOrNull
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.jsonObject
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.Base64
import kotlin.math.cos
import kotlin.math.sin

/**
 * glTF 2.0 (`.gltf` with external or embedded buffers, and binary `.glb`): every triangle
 * primitive of the default scene, with node transforms applied, and its materials. Models are
 * shown in the pose they are stored in: skins, morph targets and animations are not played.
 */
object GltfParser {
    private val json = Json { ignoreUnknownKeys = true }

    fun parseGlb(bytes: ByteArray, findTexture: (String) -> TextureSource? = { null }): Mesh {
        val buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        require(bytes.size >= 20 && buffer.getInt(0) == 0x46546C67) { "Not a GLB file" }
        var offset = 12
        var document: String? = null
        var binary: ByteBuffer? = null
        while (offset + 8 <= bytes.size) {
            val length = buffer.getInt(offset)
            val type = buffer.getInt(offset + 4)
            val start = offset + 8
            require(length >= 0 && length <= bytes.size - start) { "Damaged GLB file" }
            when (type) {
                0x4E4F534A -> document = String(bytes, start, length, Charsets.UTF_8)
                // A view of the file, not a copy: scanned models are large.
                0x004E4942 -> binary = slice(buffer, start, length)
            }
            offset = start + length
        }
        val text = document ?: error("GLB without JSON chunk")
        return Reader(json.parseToJsonElement(text).jsonObject, binary, { uri -> error("External buffer $uri in a GLB file") }, findTexture).read()
    }

    /**
     * @param readUri bytes of an external buffer
     * @param findTexture an external image, or null when it is missing (the model is still shown)
     */
    fun parseGltf(text: String, findTexture: (String) -> TextureSource? = { null }, readUri: (String) -> ByteArray): Mesh =
        Reader(json.parseToJsonElement(text).jsonObject, null, readUri, findTexture).read()

    /** Values one accessor may hold: tangents or colors of [ModelLoader.MAX_VERTICES] vertices. */
    private const val MAX_ACCESSOR_VALUES = ModelLoader.MAX_VERTICES * 4

    /** Node visits in one scene, instances included. */
    private const val MAX_NODE_VISITS = 100_000

    /** Geometry compressed with codecs the viewer does not have. */
    private val COMPRESSED = mapOf("KHR_draco_mesh_compression" to "Draco", "EXT_meshopt_compression" to "meshopt", "KHR_meshopt_compression" to "meshopt")

    private class Reader(
        private val root: JsonObject,
        private val glbBuffer: ByteBuffer?,
        private val readUri: (String) -> ByteArray,
        findTexture: (String) -> TextureSource?,
    ) {
        private val views = root.objects("bufferViews")
        private val accessors = root.objects("accessors")
        private val meshes = root.objects("meshes")
        private val nodes = root.objects("nodes")
        private val buffers = root.objects("buffers").mapIndexed(::readBuffer)

        private val materials = GltfMaterials(root, findTexture) { view ->
            val description = views[view]
            slice(buffers[description.int("buffer")], description.int("byteOffset"), description.int("byteLength"))
        }

        private val positions = FloatList()
        private val normals = FloatList()
        private val texCoords = FloatList(0)
        private val colors = FloatList(0)
        private val collector = PartCollector()
        private val vertexCount get() = positions.size / 3

        /** Nodes may name the same child many times: count visits so a crafted graph cannot loop for hours. */
        private var visits = 0

        fun read(): Mesh {
            val required = root.array("extensionsRequired").mapNotNull { (it as? JsonPrimitive)?.contentOrNull }
            required.firstNotNullOfOrNull { COMPRESSED[it] }?.let { error("This model is compressed with $it, which the viewer cannot open. Export it without compression.") }

            val scene = root.objects("scenes").getOrNull(root.int("scene"))
            if (scene?.get("nodes") != null) {
                scene.ints("nodes").forEach { visit(it, Matrices.identity(), 0) }
            } else {
                meshes.indices.forEach { addMesh(it, meshes[it].string("name").orEmpty(), Matrices.identity()) }
            }
            val (indices, parts) = collector.build(materials.all)
            return Mesh(
                positions.toArray(), normals.toArray(), indices,
                texCoords = texCoords.takeIf { it.size > 0 }?.apply { padTo(vertexCount * 2, 0f) }?.toArray(),
                colors = colors.takeIf { it.size > 0 }?.apply { padTo(vertexCount * 4, 1f) }?.let(::packColors),
                materials = materials.all,
                parts = parts,
                textures = materials.images,
                missingTextures = materials.missing,
            )
        }

        private fun readBuffer(index: Int, description: JsonObject): ByteBuffer {
            val uri = description.string("uri")
            if (uri == null) return glbBuffer ?: if (index == 0) ByteBuffer.allocate(0) else error("Missing buffer $index")
            val bytes = if (uri.startsWith("data:")) decodeDataUri(uri) else readUri(decodeUri(uri))
            return ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        }

        private fun visit(nodeIndex: Int, parent: FloatArray, depth: Int) {
            if (depth > 64) return
            require(++visits <= MAX_NODE_VISITS) { "Damaged glTF file: the node tree has more than $MAX_NODE_VISITS nodes" }
            val node = nodes[nodeIndex]
            val matrix = Matrices.multiply(parent, nodeMatrix(node))
            node.intOrNull("mesh")?.let { mesh ->
                addMesh(mesh, node.string("name") ?: meshes[mesh].string("name").orEmpty(), matrix)
            }
            node.ints("children").forEach { visit(it, matrix, depth + 1) }
        }

        private fun nodeMatrix(node: JsonObject): FloatArray =
            node.floats("matrix")?.takeIf { it.size == 16 } ?: Matrices.compose(
                node.floats("translation")?.takeIf { it.size == 3 } ?: floatArrayOf(0f, 0f, 0f),
                node.floats("rotation")?.takeIf { it.size == 4 } ?: floatArrayOf(0f, 0f, 0f, 1f),
                node.floats("scale")?.takeIf { it.size == 3 } ?: floatArrayOf(1f, 1f, 1f),
            )

        private fun addMesh(meshIndex: Int, name: String, matrix: FloatArray) {
            for (primitive in meshes[meshIndex].objects("primitives")) {
                val mode = primitive.intOrNull("mode") ?: TRIANGLES
                if (mode in TRIANGLES..TRIANGLE_FAN) addPrimitive(primitive, mode, name, matrix)
            }
        }

        private fun addPrimitive(primitive: JsonObject, mode: Int, name: String, matrix: FloatArray) {
            val attributes = primitive.child("attributes") ?: return
            val p = accessor(attributes.intOrNull("POSITION") ?: return, 3)
            val count = p.size / 3
            val base = vertexCount
            require(base + count <= ModelLoader.MAX_VERTICES) { "The model has more than ${ModelLoader.MAX_VERTICES} vertices" }

            val corners = corners(primitive, mode, count)
            // A mirrored node turns its triangles inside out: swap two corners to undo it.
            val mirrored = Matrices.determinant(matrix) < 0
            val material = materials.indexOf(primitive.intOrNull("material"), hasColors = "COLOR_0" in attributes)
            collector.select(name, material)
            for (t in 0 until corners.size / 3) {
                val b = base + corners[t * 3 + 1]
                val c = base + corners[t * 3 + 2]
                collector.triangle(base + corners[t * 3], if (mirrored) c else b, if (mirrored) b else c)
            }

            val n = attributes.intOrNull("NORMAL")?.let { accessor(it, 3) }?.takeIf { it.size == p.size } ?: Mesh.computeNormals(p, corners)
            val normalMatrix = Matrices.normalMatrix(matrix)
            for (v in 0 until count) {
                Matrices.transformPoint(matrix, p[v * 3], p[v * 3 + 1], p[v * 3 + 2]).forEach { positions += it }
                Matrices.transformDirection(normalMatrix, n[v * 3], n[v * 3 + 1], n[v * 3 + 2]).forEach { normals += it }
            }
            addTexCoords(attributes, materials.uvOf(material), base, count)
            addColors(attributes, base, count)
        }

        /** Corners of the triangles as vertex numbers of the primitive. */
        private fun corners(primitive: JsonObject, mode: Int, count: Int): IntArray {
            // Indices are whole numbers below the primitive's vertex count; anything else is damage.
            val order = primitive.intOrNull("indices")?.let { accessor(it, 1) }?.let { values ->
                IntArray(values.size) { i ->
                    val value = values[i]
                    require(value >= 0f && value < count) { "Damaged glTF file: index $value of $count vertices" }
                    value.toInt()
                }
            } ?: IntArray(count) { it }
            val triangles = maxOf(0, order.size - 2)
            return when (mode) {
                TRIANGLE_STRIP -> IntArray(triangles * 3) { i ->
                    val t = i / 3
                    // Every other triangle of a strip runs the other way round.
                    order[t + if (t % 2 == 0) i % 3 else intArrayOf(1, 0, 2)[i % 3]]
                }
                TRIANGLE_FAN -> IntArray(triangles * 3) { i -> if (i % 3 == 0) order[0] else order[i / 3 + i % 3] }
                else -> if (order.size % 3 == 0) order else order.copyOf(order.size / 3 * 3)
            }
        }

        private fun addTexCoords(attributes: JsonObject, uv: UvTransform, base: Int, count: Int) {
            val values = (attributes.intOrNull("TEXCOORD_${uv.set}") ?: attributes.intOrNull("TEXCOORD_0"))?.let { accessor(it, 2) } ?: return
            if (values.size != count * 2) return
            texCoords.padTo(base * 2, 0f) // earlier primitives without coordinates
            for (v in 0 until count) {
                val s = values[v * 2] * uv.scaleX
                val t = values[v * 2 + 1] * uv.scaleY
                texCoords += uv.offsetX + uv.cos * s + uv.sin * t
                texCoords += uv.offsetY - uv.sin * s + uv.cos * t
            }
        }

        private fun addColors(attributes: JsonObject, base: Int, count: Int) {
            val index = attributes.intOrNull("COLOR_0") ?: return
            val components = if (accessors[index].string("type") == "VEC3") 3 else 4
            val values = accessor(index, components)
            if (values.size != count * components) return
            colors.padTo(base * 4, 1f)
            for (v in 0 until count) {
                for (c in 0..2) colors += Material.linearToSrgb(values[v * components + c])
                colors += if (components == 4) values[v * 4 + 3] else 1f
            }
        }

        private fun packColors(values: FloatList) = ByteArray(values.size) { (values[it] * 255 + 0.5f).toInt().coerceIn(0, 255).toByte() }

        private fun FloatList.padTo(target: Int, value: Float) { while (size < target) this += value }

        /** Values of an accessor that must have [components] numbers per element. */
        private fun accessor(index: Int, components: Int): FloatArray {
            val a = accessors[index]
            val count = a.int("count")
            val actual = when (a.string("type")) { "VEC2" -> 2; "VEC3" -> 3; "VEC4" -> 4; "MAT4" -> 16; else -> 1 }
            require(actual == components) { "Damaged glTF file: accessor $index has $actual numbers per element, not $components" }
            // The count comes from the file: bound it before allocating anything for it.
            require(count in 0..MAX_ACCESSOR_VALUES / components) { "Damaged glTF file: accessor $index holds $count values" }
            val result = FloatArray(count * components)
            val view = views[a.intOrNull("bufferView") ?: return result]
            val data = buffers[view.int("buffer")]
            val type = a.int("componentType")
            val normalized = (a["normalized"] as? JsonPrimitive)?.booleanOrNull == true
            val size = componentSize(type)
            val stride = view.intOrNull("byteStride") ?: (size * components)
            val offsets = listOf(view.int("byteOffset"), a.int("byteOffset"))
            require(offsets.all { it >= 0 } && stride >= 0) { "Damaged glTF file: accessor $index" }
            if (count > 0) {
                val end = offsets.sumOf { it.toLong() } + (count - 1).toLong() * stride + components.toLong() * size
                require(end <= data.limit()) { "Damaged glTF file: accessor $index reads past its buffer" }
            }
            val start = offsets.sum()
            for (i in 0 until count) for (c in 0 until components) {
                result[i * components + c] = component(data, start + i * stride + c * size, type, normalized)
            }
            return result
        }

        private fun component(data: ByteBuffer, at: Int, type: Int, normalized: Boolean): Float = when (type) {
            5126 -> data.getFloat(at)
            5125 -> (data.getInt(at).toLong() and 0xFFFFFFFFL).toFloat()
            5123 -> (data.getShort(at).toInt() and 0xFFFF).let { if (normalized) it / 65535f else it.toFloat() }
            5122 -> data.getShort(at).toInt().let { if (normalized) maxOf(it / 32767f, -1f) else it.toFloat() }
            5121 -> (data.get(at).toInt() and 0xFF).let { if (normalized) it / 255f else it.toFloat() }
            5120 -> data.get(at).toInt().let { if (normalized) maxOf(it / 127f, -1f) else it.toFloat() }
            else -> 0f
        }

        private fun componentSize(type: Int) = when (type) { 5120, 5121 -> 1; 5122, 5123 -> 2; else -> 4 }
    }

    private const val TRIANGLES = 4
    private const val TRIANGLE_STRIP = 5
    private const val TRIANGLE_FAN = 6

    internal fun decodeDataUri(uri: String): ByteArray = Base64.getMimeDecoder().decode(uri.substringAfter(","))

    /** `%20` and the like; a plus sign is a plus sign in a path. */
    internal fun decodeUri(uri: String): String = java.net.URLDecoder.decode(uri.replace("+", "%2B"), "UTF-8")

    internal fun slice(buffer: ByteBuffer, offset: Int, length: Int): ByteBuffer {
        require(offset >= 0 && length >= 0 && offset <= buffer.limit() - length) { "Damaged glTF file: a view reads past its buffer" }
        val view = buffer.duplicate()
        view.position(offset)
        view.limit(offset + length)
        return view.slice().order(ByteOrder.LITTLE_ENDIAN)
    }
}

/** Which coordinates a material's textures use, and how they are moved, scaled and turned (`KHR_texture_transform`). */
internal class UvTransform(
    val set: Int = 0,
    val offsetX: Float = 0f,
    val offsetY: Float = 0f,
    val scaleX: Float = 1f,
    val scaleY: Float = 1f,
    rotation: Float = 0f,
) {
    val cos = cos(rotation)
    val sin = sin(rotation)
}

/** The materials, textures and images of a glTF document. */
private class GltfMaterials(
    root: JsonObject,
    private val findTexture: (String) -> TextureSource?,
    private val bufferView: (Int) -> ByteBuffer,
) {
    private val textures = root.objects("textures")
    private val samplers = root.objects("samplers")
    private val imageList = root.objects("images")
    private val table = TextureTable { key -> openImage(key.toInt()) }

    private val uvTransforms = ArrayList<UvTransform>()
    private val fromFile = root.objects("materials").map(::convert)

    /** The materials of the file, then the ones for primitives that name none. */
    val all: List<Material> = fromFile + Material.PLAIN + Material.VERTEX_COLORS
    val images: List<TextureSource> get() = table.sources
    val missing: List<String> get() = table.missing.map { imageName(it.toInt()) }

    fun indexOf(material: Int?, hasColors: Boolean): Int = when {
        material != null && material in fromFile.indices -> material
        hasColors -> fromFile.size + 1
        else -> fromFile.size
    }

    fun uvOf(material: Int): UvTransform = uvTransforms.getOrNull(material) ?: UvTransform()

    private fun convert(material: JsonObject): Material {
        val extensions = material.child("extensions")
        val metallicRoughness = material.child("pbrMetallicRoughness")
        // Older exporters describe the surface by its reflection color; only its base is used.
        val specular = extensions?.child("KHR_materials_pbrSpecularGlossiness")
        val base = specular?.child("diffuseTexture") ?: metallicRoughness?.child("baseColorTexture")
        val normal = material.child("normalTexture")
        val occlusion = material.child("occlusionTexture")
        val emissive = material.child("emissiveTexture")
        val surface = metallicRoughness?.child("metallicRoughnessTexture")
        val uv = uvTransform(listOfNotNull(base, normal, surface, occlusion, emissive).firstOrNull())
        uvTransforms += uv

        // One set of coordinates per vertex is kept: maps on another set would land in the wrong place.
        fun map(info: JsonObject?) = info?.takeIf { uvTransform(it).set == uv.set }?.let(::textureRef)

        val strength = extensions?.child("KHR_materials_emissive_strength")?.float("emissiveStrength") ?: 1f
        return Material(
            name = material.string("name").orEmpty(),
            baseColor = ((specular?.floats("diffuseFactor") ?: metallicRoughness?.floats("baseColorFactor"))?.takeIf { it.size == 4 } ?: floatArrayOf(1f, 1f, 1f, 1f)).toList(),
            metallic = if (specular != null) 0f else metallicRoughness?.float("metallicFactor") ?: 1f,
            roughness = if (specular != null) 1 - (specular.float("glossinessFactor") ?: 1f) else metallicRoughness?.float("roughnessFactor") ?: 1f,
            emissive = (material.floats("emissiveFactor")?.takeIf { it.size == 3 } ?: floatArrayOf(0f, 0f, 0f)).map { it * strength },
            normalScale = normal?.float("scale") ?: 1f,
            occlusionStrength = occlusion?.float("strength") ?: 1f,
            alphaMode = AlphaMode.entries.firstOrNull { it.name == material.string("alphaMode") } ?: AlphaMode.OPAQUE,
            alphaCutoff = material.float("alphaCutoff") ?: 0.5f,
            doubleSided = (material["doubleSided"] as? JsonPrimitive)?.booleanOrNull == true,
            unlit = extensions?.containsKey("KHR_materials_unlit") == true,
            transmission = (extensions?.child("KHR_materials_transmission")?.float("transmissionFactor") ?: 0f).coerceIn(0f, 1f),
            baseColorMap = map(base),
            metallicRoughnessMap = if (specular == null) map(surface) else null,
            normalMap = map(normal),
            occlusionMap = map(occlusion),
            emissiveMap = map(emissive),
        )
    }

    private fun uvTransform(info: JsonObject?): UvTransform {
        val transform = info?.child("extensions")?.child("KHR_texture_transform")
        val offset = transform?.floats("offset")?.takeIf { it.size == 2 } ?: floatArrayOf(0f, 0f)
        val scale = transform?.floats("scale")?.takeIf { it.size == 2 } ?: floatArrayOf(1f, 1f)
        return UvTransform(
            transform?.intOrNull("texCoord") ?: info?.int("texCoord") ?: 0,
            offset[0], offset[1], scale[0], scale[1], transform?.float("rotation") ?: 0f,
        )
    }

    private fun textureRef(info: JsonObject): TextureRef? {
        val texture = textures.getOrNull(info.intOrNull("index") ?: return null) ?: return null
        val extensions = texture.child("extensions")
        val source = extensions?.child("EXT_texture_webp")?.intOrNull("source") ?: texture.intOrNull("source")
            ?: extensions?.child("KHR_texture_basisu")?.intOrNull("source") ?: return null
        val image = table.add(source.toString()) ?: return null
        val sampler = texture.intOrNull("sampler")?.let(samplers::getOrNull)
        return TextureRef(image, wrap(sampler?.intOrNull("wrapS")), wrap(sampler?.intOrNull("wrapT")), nearest = sampler?.intOrNull("magFilter") == 9728)
    }

    private fun wrap(mode: Int?) = when (mode) { 33071 -> TextureWrap.CLAMP; 33648 -> TextureWrap.MIRROR; else -> TextureWrap.REPEAT }

    private fun openImage(index: Int): TextureSource? {
        val image = imageList.getOrNull(index) ?: return null
        // Basis Universal images need a transcoder: they count as missing.
        if (image.string("mimeType") == "image/ktx2" || image.string("uri")?.endsWith(".ktx2") == true) return null
        val uri = image.string("uri")
        if (uri == null) {
            val data = bufferView(image.intOrNull("bufferView") ?: return null)
            return TextureSource(imageName(index)) { ByteArray(data.limit()).also { data.duplicate().get(it) } }
        }
        return if (uri.startsWith("data:")) TextureSource(imageName(index)) { GltfParser.decodeDataUri(uri) } else findTexture(GltfParser.decodeUri(uri))
    }

    private fun imageName(index: Int): String {
        val image = imageList.getOrNull(index)
        return image?.string("name") ?: image?.string("uri")?.takeUnless { it.startsWith("data:") }?.let(GltfParser::decodeUri) ?: "image $index"
    }
}

private fun JsonObject.child(key: String): JsonObject? = this[key] as? JsonObject
private fun JsonObject.array(key: String): List<kotlinx.serialization.json.JsonElement> = (this[key] as? JsonArray).orEmpty()
private fun JsonObject.objects(key: String): List<JsonObject> = array(key).map { it.jsonObject }
private fun JsonObject.ints(key: String): List<Int> = array(key).mapNotNull { (it as? JsonPrimitive)?.intOrNull }
private fun JsonObject.floats(key: String): FloatArray? =
    (this[key] as? JsonArray)?.map { (it as? JsonPrimitive)?.floatOrNull ?: 0f }?.toFloatArray()
private fun JsonObject.string(key: String): String? = (this[key] as? JsonPrimitive)?.contentOrNull
private fun JsonObject.float(key: String): Float? = (this[key] as? JsonPrimitive)?.floatOrNull
private fun JsonObject.intOrNull(key: String): Int? = (this[key] as? JsonPrimitive)?.intOrNull
private fun JsonObject.int(key: String): Int = intOrNull(key) ?: 0
