package io.nativeforge.core.assets

import java.util.StringTokenizer

/**
 * Wavefront OBJ: vertices (with the common color extension), texture coordinates, normals,
 * polygons (fanned into triangles, negative indices allowed), objects, groups and materials.
 */
object ObjParser {
    /**
     * @param readMaterials text of a material library by the name the model gives it, or null
     * @param findTexture an image named by a material, or null
     */
    fun parse(text: String, readMaterials: (String) -> String? = { null }, findTexture: (String) -> TextureSource? = { null }): Mesh =
        Reader(readMaterials, findTexture).read(text)

    private data class Corner(val position: Int, val texCoord: Int, val normal: Int)

    private class Reader(private val readMaterials: (String) -> String?, findTexture: (String) -> TextureSource?) {
        private val sourcePositions = FloatList()
        private val sourceTexCoords = FloatList()
        private val sourceNormals = FloatList()

        /** One rgb per position, empty until a vertex has a color. */
        private val sourceColors = FloatList(0)

        private val corners = ArrayList<Corner>()
        private val cornerIds = HashMap<Corner, Int>()
        private val collector = PartCollector()

        private val textures = TextureTable(findTexture)
        private val materials = ArrayList<Material>().apply { add(Material.PLAIN) }
        private val materialIds = HashMap<String, Int>()
        private var material = 0
        private var objectName = ""

        fun read(text: String): Mesh {
            collector.select("", 0)
            text.lineSequence().forEach { raw ->
                val line = raw.substringBefore('#').trim()
                if (line.isNotEmpty()) statement(line)
            }
            return build()
        }

        private fun statement(line: String) {
            val tokens = StringTokenizer(line)
            when (tokens.nextToken()) {
                "v" -> {
                    sourcePositions.addValues(tokens, 3)
                    // "v x y z r g b"; a single extra value is the w coordinate.
                    if (tokens.countTokens() >= 3) {
                        while (sourceColors.size < sourcePositions.size - 3) sourceColors += 1f
                        sourceColors.addValues(tokens, 3)
                    }
                }
                "vt" -> { sourceTexCoords.addValues(tokens, 2) }
                "vn" -> sourceNormals.addValues(tokens, 3)
                "f" -> face(tokens)
                "o", "g" -> { objectName = line.substring(1).trim(); collector.select(objectName, material) }
                "usemtl" -> { material = materialIds[line.substring(6).trim()] ?: 0; collector.select(objectName, material) }
                "mtllib" -> library(line.substring(6).trim())
            }
        }

        private fun FloatList.addValues(tokens: StringTokenizer, count: Int) {
            repeat(count) { this += if (tokens.hasMoreTokens()) tokens.nextToken().toFloatOrNull() ?: 0f else 0f }
        }

        private fun face(tokens: StringTokenizer) {
            if (tokens.countTokens() < 3) return
            val first = corner(tokens.nextToken())
            var previous = corner(tokens.nextToken())
            while (tokens.hasMoreTokens()) {
                val next = corner(tokens.nextToken())
                collector.triangle(first, previous, next)
                previous = next
            }
        }

        /** Vertex number of `position/texture/normal`; the last two may be missing. */
        private fun corner(token: String): Int {
            val parts = token.split('/')
            val key = Corner(
                resolve(parts[0], sourcePositions.size / 3),
                resolve(parts.getOrNull(1), sourceTexCoords.size / 2),
                resolve(parts.getOrNull(2), sourceNormals.size / 3),
            )
            return cornerIds.getOrPut(key) {
                require(key.position in 0 until sourcePositions.size / 3) { "Damaged OBJ file: face corner $token" }
                require(corners.size < ModelLoader.MAX_VERTICES) { "The model has more than ${ModelLoader.MAX_VERTICES} vertices" }
                corners += key
                corners.size - 1
            }
        }

        /** Zero-based number, or -1 when it is absent or names nothing. */
        private fun resolve(text: String?, count: Int): Int {
            val index = text?.takeIf { it.isNotEmpty() }?.toInt() ?: return -1
            return (if (index < 0) count + index else index - 1).takeIf { it in 0 until count } ?: -1
        }

        /** Names may have spaces, and one line may list several files. */
        private fun library(names: String) {
            val whole = readMaterials(names)
            val texts = if (whole != null) listOf(whole) else names.split(WHITESPACE).filter { it != names }.mapNotNull(readMaterials)
            for (material in texts.flatMap { MtlParser.parse(it, textures::add) }) {
                materialIds[material.name] = materials.size
                materials += material
            }
        }

        private fun build(): Mesh {
            val hasTexCoords = corners.any { it.texCoord >= 0 }
            val hasColors = sourceColors.size > 0
            val positions = FloatArray(corners.size * 3)
            val texCoords = if (hasTexCoords) FloatArray(corners.size * 2) else null
            val colors = if (hasColors) ByteArray(corners.size * 4) { -1 } else null
            corners.forEachIndexed { v, corner ->
                for (axis in 0..2) positions[v * 3 + axis] = sourcePositions[corner.position * 3 + axis]
                if (texCoords != null && corner.texCoord >= 0) {
                    texCoords[v * 2] = sourceTexCoords[corner.texCoord * 2]
                    texCoords[v * 2 + 1] = 1 - sourceTexCoords[corner.texCoord * 2 + 1] // OBJ counts from the bottom
                }
                if (colors != null && corner.position * 3 + 2 < sourceColors.size) {
                    for (c in 0..2) colors[v * 4 + c] = (sourceColors[corner.position * 3 + c] * 255 + 0.5f).toInt().coerceIn(0, 255).toByte()
                }
            }
            if (hasColors) materials[0] = Material.VERTEX_COLORS
            val (indices, parts) = collector.build(materials)
            return Mesh(positions, normals(indices), indices, texCoords, colors, materials, parts, textures.sources, textures.missing.toList())
        }

        /**
         * Normals of the file, and smooth ones where it has none. Those come from the positions
         * as the file shares them: a texture seam splits a vertex, but must not show as an edge.
         */
        private fun normals(indices: IntArray): FloatArray {
            val smooth = if (corners.all { it.normal >= 0 }) null else {
                Mesh.computeNormals(sourcePositions.toArray(), IntArray(indices.size) { corners[indices[it]].position })
            }
            val normals = FloatArray(corners.size * 3)
            corners.forEachIndexed { v, corner ->
                for (axis in 0..2) {
                    normals[v * 3 + axis] = if (corner.normal >= 0) sourceNormals[corner.normal * 3 + axis] else smooth!![corner.position * 3 + axis]
                }
            }
            return normals
        }
    }

    private val WHITESPACE = Regex("\\s+")
}

/** Material libraries of OBJ models, with the physically based extension (`Pr`, `Pm`, `norm`). */
internal object MtlParser {
    /** @param texture number of an image by name, or null when it is missing */
    fun parse(text: String, texture: (String) -> Int?): List<Material> {
        val materials = ArrayList<Material>()
        var values = HashMap<String, String>()
        fun finish() { if ("newmtl" in values) materials += convert(values, texture) }
        text.lineSequence().forEach { raw ->
            val line = raw.substringBefore('#').trim()
            if (line.isEmpty()) return@forEach
            val key = line.takeWhile { !it.isWhitespace() }
            if (key == "newmtl") { finish(); values = HashMap() }
            values[key.lowercase()] = line.substring(key.length).trim()
        }
        finish()
        return materials
    }

    private fun convert(values: Map<String, String>, texture: (String) -> Int?): Material {
        fun numbers(key: String) = values[key]?.split(WHITESPACE)?.mapNotNull { it.toFloatOrNull() }.orEmpty()
        fun color(key: String): List<Float>? = numbers(key).takeIf { it.isNotEmpty() }?.let { v -> List(3) { Material.srgbToLinear(v.getOrElse(it) { v[0] }) } }
        fun map(vararg keys: String): TextureRef? {
            val (name, options) = keys.firstNotNullOfOrNull { values[it] }?.let(::splitOptions) ?: return null
            val wrap = if (options["-clamp"] == "on") TextureWrap.CLAMP else TextureWrap.REPEAT
            return texture(name)?.let { TextureRef(it, wrap, wrap) }
        }

        val baseColorMap = map("map_kd", "map_ka")
        // Black multiplied by an image is black: exporters that write it mean "only the image".
        val diffuse = color("kd")?.takeUnless { baseColorMap != null && it.all { c -> c == 0f } } ?: listOf(1f, 1f, 1f)
        // Some exporters write "d 0" for solid materials; nobody models invisible ones.
        val opacity = (numbers("d").lastOrNull() ?: numbers("tr").firstOrNull()?.let { 1 - it } ?: 1f).coerceIn(0f, 1f).takeIf { it > 0f } ?: 1f
        val shininess = numbers("ns").firstOrNull()
        val emissiveMap = map("map_ke")
        return Material(
            name = values.getValue("newmtl"),
            baseColor = diffuse + opacity,
            metallic = (numbers("pm").firstOrNull() ?: 0f).coerceIn(0f, 1f),
            roughness = (numbers("pr").firstOrNull() ?: shininess?.let { kotlin.math.sqrt(2f / (it.coerceAtLeast(0f) + 2f)) } ?: 0.8f).coerceIn(0.05f, 1f),
            emissive = color("ke")?.takeUnless { emissiveMap != null && it.all { c -> c == 0f } } ?: List(3) { if (emissiveMap != null) 1f else 0f },
            alphaMode = when {
                opacity < 1f -> AlphaMode.BLEND
                "map_d" in values -> AlphaMode.MASK
                else -> AlphaMode.OPAQUE
            },
            baseColorMap = baseColorMap,
            normalMap = map("norm") ?: if (isNormalMap(values["map_bump"] ?: values["bump"])) map("map_bump", "bump") else null,
            emissiveMap = emissiveMap,
        )
    }

    /** `map_Bump` should be a gray height map, but most exporters put normal maps there. The name tells them apart. */
    private fun isNormalMap(value: String?): Boolean =
        value != null && NORMAL_NAME.containsMatchIn(splitOptions(value).first.substringAfterLast('/').substringAfterLast('\\'))

    /** File name (it may have spaces) and the options before it, such as `-bm 0.5` or `-s 1 1 1`. */
    private fun splitOptions(value: String): Pair<String, Map<String, String>> {
        var rest = value
        val options = HashMap<String, String>()
        while (rest.startsWith("-")) {
            val name = rest.takeWhile { !it.isWhitespace() }
            rest = rest.substring(name.length).trimStart()
            val most = OPTION_VALUES[name] ?: break
            for (i in 0 until most) {
                val next = rest.takeWhile { !it.isWhitespace() }
                // -o, -s and -t take one to three numbers.
                if (i > 0 && next.toFloatOrNull() == null) break
                if (i == 0) options[name] = next
                rest = rest.substring(next.length).trimStart()
            }
        }
        return rest to options
    }

    private val OPTION_VALUES = mapOf(
        "-blendu" to 1, "-blendv" to 1, "-boost" to 1, "-mm" to 2, "-o" to 3, "-s" to 3, "-t" to 3,
        "-texres" to 1, "-clamp" to 1, "-bm" to 1, "-imfchan" to 1, "-type" to 1, "-cc" to 1,
    )
    private val NORMAL_NAME = Regex("normal|nrm|norm|_n\\.|_nor", RegexOption.IGNORE_CASE)
    private val WHITESPACE = Regex("\\s+")
}
