package io.nativeforge.core.assets

/**
 * Keeps the textures of a model within the memory of a phone. Artists ship 4096 px images, and
 * a model with five materials has fifteen of them: over a gigabyte once decoded.
 */
object TextureBudget {
    /** Longest side of any texture: more is not visible on a phone's screen. */
    const val MAX_SIDE = 2048

    /** Decoded size of all textures together, mipmaps included. */
    const val MAX_BYTES = 192L * 1024 * 1024

    /** Longest side allowed for each of [count] textures, a power of two. */
    fun maxSide(count: Int, maxBytes: Long = MAX_BYTES): Int {
        var side = MAX_SIDE
        while (side > 256 && bytes(side, side) * count > maxBytes) side /= 2
        return side
    }

    /** Power of two to divide the size of an image by when decoding it, so it fits in [maxSide]. */
    fun sampleSize(width: Int, height: Int, maxSide: Int): Int {
        var sample = 1
        while (maxOf(width, height) / sample > maxSide) sample *= 2
        return sample
    }

    /** RGBA pixels plus a third for the mipmaps. */
    fun bytes(width: Int, height: Int): Long = width.toLong() * height * 4 * 4 / 3
}
