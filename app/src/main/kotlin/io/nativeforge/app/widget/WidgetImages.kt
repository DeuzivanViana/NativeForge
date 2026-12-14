package io.nativeforge.app.widget

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Shader
import io.nativeforge.core.common.SafeFiles
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStream

/** Images of project widgets: importing a picked picture and drawing it round for the launcher. */
internal object WidgetImages {
    /** Side of the image stored in the project: plenty for a widget, small in git. */
    private const val STORED_SIDE = 256

    /**
     * Decodes the picture [open] gives (called twice: size, then pixels), scales it to at most
     * [STORED_SIDE] px and writes it to [target] as PNG, replacing the old one atomically.
     * @return false when it is not an image Android can decode.
     */
    fun import(open: () -> InputStream?, target: File): Boolean {
        val source = decodeSampled(STORED_SIDE, { open() }) ?: return false
        val scale = minOf(1f, STORED_SIDE / maxOf(source.width, source.height).toFloat())
        val bitmap = if (scale < 1f) {
            Bitmap.createScaledBitmap(source, (source.width * scale).toInt().coerceAtLeast(1), (source.height * scale).toInt().coerceAtLeast(1), true)
        } else {
            source
        }
        val png = ByteArrayOutputStream().also { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }.toByteArray()
        SafeFiles.writeBytesAtomically(target, png)
        return true
    }

    /**
     * [file] cropped to its centre square and masked to a circle of [side] px, as the widget
     * draws it; null when it cannot be decoded. Kept small: a widget's bitmaps are sent to the
     * launcher in one parcel, which has a size limit.
     */
    fun round(file: File, side: Int): Bitmap? {
        val source = decodeSampled(side) { file.inputStream() } ?: return null
        val crop = minOf(source.width, source.height)
        val scale = side / crop.toFloat()
        val shader = BitmapShader(source, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP).apply {
            setLocalMatrix(
                Matrix().apply {
                    postTranslate(-(source.width - crop) / 2f, -(source.height - crop) / 2f)
                    postScale(scale, scale)
                },
            )
        }
        val output = Bitmap.createBitmap(side, side, Bitmap.Config.ARGB_8888)
        val paint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG).apply { this.shader = shader }
        Canvas(output).drawCircle(side / 2f, side / 2f, side / 2f, paint)
        return output
    }

    /**
     * Decodes at a power-of-two fraction of the image's size that is still at least [minSide]
     * px on its shorter side: a camera photo decoded whole takes 50 MB or more.
     */
    private fun decodeSampled(minSide: Int, open: () -> InputStream?): Bitmap? = runCatching {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        // Decoding only the bounds always returns null: check the stream, not the result.
        (open() ?: return null).use { BitmapFactory.decodeStream(it, null, bounds) }
        if (bounds.outWidth <= 0 || bounds.outHeight <= 0) return null
        var sample = 1
        while (minOf(bounds.outWidth, bounds.outHeight) / (sample * 2) >= minSide) sample *= 2
        val options = BitmapFactory.Options().apply { inSampleSize = sample }
        open()?.use { BitmapFactory.decodeStream(it, null, options) }
    }.getOrNull()
}
