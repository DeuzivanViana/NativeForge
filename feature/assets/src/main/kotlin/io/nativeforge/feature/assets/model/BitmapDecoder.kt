package io.nativeforge.feature.assets.model

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import io.nativeforge.core.assets.TextureBudget
import io.nativeforge.core.assets.TextureSource
import io.nativeforge.core.assets.TgaDecoder

/** Decodes the images of a model with Android, and TGA with [TgaDecoder]. */
internal object BitmapDecoder {

    fun decode(source: TextureSource, maxSide: Int): Pixels {
        val bytes = source.read()
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
        return if (bounds.outWidth > 0) decodeBitmap(bytes, bounds.outWidth, bounds.outHeight, maxSide) else decodeTga(bytes, maxSide)
    }

    private fun decodeBitmap(bytes: ByteArray, width: Int, height: Int, maxSide: Int): Pixels {
        val options = BitmapFactory.Options().apply {
            inSampleSize = TextureBudget.sampleSize(width, height, maxSide)
            inPreferredConfig = Bitmap.Config.ARGB_8888
            // Materials may use alpha for something else: the colors must not be multiplied by it.
            inPremultiplied = false
        }
        val bitmap = checkNotNull(BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)) { "Android cannot decode this image" }
        try {
            val rgba = GpuTextures.buffer(bitmap.width, bitmap.height)
            bitmap.copyPixelsToBuffer(rgba)
            rgba.position(0)
            return Pixels(bitmap.width, bitmap.height, rgba, width, height)
        } finally {
            bitmap.recycle()
        }
    }

    private fun decodeTga(bytes: ByteArray, maxSide: Int): Pixels {
        val full = TgaDecoder.decode(bytes)
        val image = full.reduced(TextureBudget.sampleSize(full.width, full.height, maxSide))
        val rgba = GpuTextures.buffer(image.width, image.height)
        for (pixel in image.argb) {
            rgba.put((pixel shr 16).toByte()).put((pixel shr 8).toByte()).put(pixel.toByte()).put((pixel ushr 24).toByte())
        }
        rgba.position(0)
        return Pixels(image.width, image.height, rgba, full.width, full.height)
    }
}
