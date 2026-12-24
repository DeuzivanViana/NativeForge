package io.nativeforge.feature.assets.model

import android.opengl.GLES30
import io.nativeforge.core.assets.Mesh
import io.nativeforge.core.assets.TextureBudget
import io.nativeforge.core.assets.TextureRef
import io.nativeforge.core.assets.TextureSource
import io.nativeforge.core.assets.TextureWrap
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Decoded image: RGBA bytes, not multiplied by alpha, and the size it had in the file. */
internal class Pixels(val width: Int, val height: Int, val rgba: ByteBuffer, val fileWidth: Int, val fileHeight: Int)

/** Decodes an image of a model, shrunk so that no side is longer than `maxSide`. */
internal typealias TextureDecoder = (source: TextureSource, maxSide: Int) -> Pixels

/** What the information panel says about an image; null while it waits to be decoded. */
internal data class TextureStatus(val width: Int, val height: Int, val failed: Boolean = false)

/**
 * The textures of a model on the GPU. The model appears at once in plain colors and gets its
 * images one per frame ([loadNext]), so gestures keep working meanwhile.
 * All calls belong to the GL thread.
 */
internal class GpuTextures(
    private val mesh: Mesh,
    private val decode: TextureDecoder,
    private val onStatus: (index: Int, status: TextureStatus) -> Unit,
) {
    /** The same image is stored apart for color (sRGB) and for data (linear). */
    private data class Key(val texture: Int, val color: Boolean)

    private val names = HashMap<Key, Int>()
    private val waiting: ArrayDeque<Key>
    private val samplers = HashMap<Triple<TextureWrap, TextureWrap, Boolean>, Int>()
    private val maxSide: Int
    private val anisotropy: Float

    /** One white pixel: a map that is absent, still waiting or damaged changes nothing. */
    private val white: Int

    init {
        val keys = LinkedHashSet<Key>()
        // Base colors first: they make the largest difference.
        mesh.materials.forEach { m -> m.baseColorMap?.let { keys += Key(it.texture, true) } }
        mesh.materials.forEach { m ->
            m.emissiveMap?.let { keys += Key(it.texture, true) }
            listOfNotNull(m.normalMap, m.metallicRoughnessMap, m.occlusionMap).forEach { keys += Key(it.texture, false) }
        }
        waiting = ArrayDeque(keys)
        maxSide = minOf(TextureBudget.maxSide(keys.size), IntArray(1).also { GLES30.glGetIntegerv(GLES30.GL_MAX_TEXTURE_SIZE, it, 0) }[0])
        val extensions = GLES30.glGetString(GLES30.GL_EXTENSIONS).orEmpty()
        anisotropy = if ("GL_EXT_texture_filter_anisotropic" in extensions) 4f else 1f
        white = create(1, 1, ByteBuffer.allocateDirect(4).put(byteArrayOf(-1, -1, -1, -1)).apply { position(0) }, color = false)
    }

    /** Decodes and uploads one image; false when none was waiting, so there is nothing new to draw. */
    fun loadNext(): Boolean {
        val key = waiting.removeFirstOrNull() ?: return false
        // Not only exceptions: an image may be larger than the memory that is left.
        runCatching { decode(mesh.textures[key.texture], maxSide) }.fold(
            onSuccess = { pixels ->
                names[key] = create(pixels.width, pixels.height, pixels.rgba, key.color)
                onStatus(key.texture, TextureStatus(pixels.fileWidth, pixels.fileHeight))
            },
            onFailure = { onStatus(key.texture, TextureStatus(0, 0, failed = true)) },
        )
        return true
    }

    /** Binds [ref] to texture [unit]; false when there is only the white pixel to show. */
    fun bind(unit: Int, ref: TextureRef?, color: Boolean): Boolean {
        val name = ref?.let { names[Key(it.texture, color)] }
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0 + unit)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, name ?: white)
        GLES30.glBindSampler(unit, if (name != null) sampler(ref) else 0)
        return name != null
    }

    private fun create(width: Int, height: Int, rgba: ByteBuffer, color: Boolean): Int {
        val name = IntArray(1).also { GLES30.glGenTextures(1, it, 0) }[0]
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, name)
        val format = if (color) GLES30.GL_SRGB8_ALPHA8 else GLES30.GL_RGBA8
        GLES30.glTexImage2D(GLES30.GL_TEXTURE_2D, 0, format, width, height, 0, GLES30.GL_RGBA, GLES30.GL_UNSIGNED_BYTE, rgba)
        GLES30.glGenerateMipmap(GLES30.GL_TEXTURE_2D)
        return name
    }

    /** Wrapping and smoothing belong to each use of an image, not to the image. */
    private fun sampler(ref: TextureRef): Int = samplers.getOrPut(Triple(ref.wrapS, ref.wrapT, ref.nearest)) {
        val name = IntArray(1).also { GLES30.glGenSamplers(1, it, 0) }[0]
        GLES30.glSamplerParameteri(name, GLES30.GL_TEXTURE_WRAP_S, wrap(ref.wrapS))
        GLES30.glSamplerParameteri(name, GLES30.GL_TEXTURE_WRAP_T, wrap(ref.wrapT))
        GLES30.glSamplerParameteri(name, GLES30.GL_TEXTURE_MAG_FILTER, if (ref.nearest) GLES30.GL_NEAREST else GLES30.GL_LINEAR)
        GLES30.glSamplerParameteri(name, GLES30.GL_TEXTURE_MIN_FILTER, GLES30.GL_LINEAR_MIPMAP_LINEAR)
        if (anisotropy > 1f) GLES30.glSamplerParameterf(name, TEXTURE_MAX_ANISOTROPY, anisotropy)
        name
    }

    private fun wrap(mode: TextureWrap) = when (mode) {
        TextureWrap.REPEAT -> GLES30.GL_REPEAT
        TextureWrap.CLAMP -> GLES30.GL_CLAMP_TO_EDGE
        TextureWrap.MIRROR -> GLES30.GL_MIRRORED_REPEAT
    }

    companion object {
        private const val TEXTURE_MAX_ANISOTROPY = 0x84FE

        /** RGBA bytes in a buffer OpenGL can read. */
        fun buffer(width: Int, height: Int): ByteBuffer = ByteBuffer.allocateDirect(width * height * 4).order(ByteOrder.nativeOrder())
    }
}
