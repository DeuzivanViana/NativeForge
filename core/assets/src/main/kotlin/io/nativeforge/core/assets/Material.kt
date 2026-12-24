package io.nativeforge.core.assets

import kotlin.math.pow

/** How a texture continues outside the 0..1 range of its coordinates. */
enum class TextureWrap { REPEAT, CLAMP, MIRROR }

/** An image of a model, still encoded (PNG, JPEG, WebP, TGA...). It is read only when it is drawn. */
class TextureSource(val name: String, private val reader: () -> ByteArray) {
    /** The encoded bytes. Blocking. */
    fun read(): ByteArray = reader()
}

/** Use of image number [texture] of [Mesh.textures] by a material. */
data class TextureRef(
    val texture: Int,
    val wrapS: TextureWrap = TextureWrap.REPEAT,
    val wrapT: TextureWrap = TextureWrap.REPEAT,
    /** Pixel art: no smoothing between texels. */
    val nearest: Boolean = false,
)

enum class AlphaMode {
    OPAQUE,

    /** Texels below [Material.alphaCutoff] are holes (leaves, fences). */
    MASK,

    /** Mixed with what is behind (glass). */
    BLEND,
}

/** Metallic-roughness material, the model of glTF 2.0. Color factors are linear, not sRGB. */
data class Material(
    val name: String = "",
    val baseColor: List<Float> = listOf(1f, 1f, 1f, 1f),
    val metallic: Float = 0f,
    val roughness: Float = 0.6f,
    val emissive: List<Float> = listOf(0f, 0f, 0f),
    val normalScale: Float = 1f,
    val occlusionStrength: Float = 1f,
    val alphaMode: AlphaMode = AlphaMode.OPAQUE,
    val alphaCutoff: Float = 0.5f,
    /** Both sides of the triangles are drawn. Formats that say nothing about it get true. */
    val doubleSided: Boolean = true,
    /** Colors shown as they are, without lights. */
    val unlit: Boolean = false,
    /** How much light goes through the surface, from 0 to 1 (glass). */
    val transmission: Float = 0f,
    val baseColorMap: TextureRef? = null,
    /** Roughness in green, metallic in blue. */
    val metallicRoughnessMap: TextureRef? = null,
    val normalMap: TextureRef? = null,
    /** Ambient occlusion in red. */
    val occlusionMap: TextureRef? = null,
    val emissiveMap: TextureRef? = null,
) {
    /** The surface lets what is behind show through, so it is drawn after everything solid. */
    val translucent: Boolean get() = alphaMode == AlphaMode.BLEND || transmission > 0f

    val maps: List<TextureRef> get() = listOfNotNull(baseColorMap, metallicRoughnessMap, normalMap, occlusionMap, emissiveMap)

    companion object {
        /** Light gray plastic, for models without materials. */
        val PLAIN = Material(baseColor = listOf(0.6f, 0.62f, 0.67f, 1f))

        /** Neutral base for models that only have a color per vertex. */
        val VERTEX_COLORS = Material(roughness = 0.8f)

        internal fun srgbToLinear(value: Float): Float {
            val v = value.coerceIn(0f, 1f)
            return if (v <= 0.04045f) v / 12.92f else ((v + 0.055f) / 1.055f).pow(2.4f)
        }

        internal fun linearToSrgb(value: Float): Float {
            val v = value.coerceIn(0f, 1f)
            return if (v <= 0.0031308f) v * 12.92f else 1.055f * v.pow(1 / 2.4f) - 0.055f
        }
    }
}

/** A run of triangles of [Mesh.indices] that share a material: one object, or one material of it. */
data class MeshPart(val name: String, val firstIndex: Int, val indexCount: Int, val material: Int) {
    val triangleCount: Int get() = indexCount / 3
}
