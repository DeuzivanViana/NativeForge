package io.nativeforge.core.assets

import kotlin.math.cos
import kotlin.math.sin
import kotlin.math.sqrt

/** Directions the viewer can look from. Angles in degrees. */
enum class CameraPreset(val yaw: Float, val pitch: Float) {
    FRONT(0f, 0f), BACK(180f, 0f), LEFT(90f, 0f), RIGHT(-90f, 0f), TOP(0f, 90f), BOTTOM(0f, -90f)
}

/**
 * Camera that turns around a point. The model it looks at is one unit in size and centered on
 * the origin. Immutable, so gestures replace it on the main thread while the renderer reads it.
 */
data class OrbitCamera(
    val yaw: Float = 30f,
    val pitch: Float = 20f,
    val distance: Float = DEFAULT_DISTANCE,
    /** Distance the camera goes back to: see [framing]. */
    val homeDistance: Float = distance,
    val targetX: Float = 0f,
    val targetY: Float = 0f,
    val targetZ: Float = 0f,
    /** Parallel lines stay parallel, as in technical drawings. */
    val orthographic: Boolean = false,
) {
    fun orbit(yawDegrees: Float, pitchDegrees: Float) =
        copy(yaw = (yaw + yawDegrees) % 360f, pitch = (pitch + pitchDegrees).coerceIn(-90f, 90f))

    fun zoom(factor: Float) = copy(distance = (distance / factor).coerceIn(MIN_DISTANCE, MAX_DISTANCE))

    /** Moves the model with a finger that went [dx], [dy] pixels (y down) on a view whose short side has [shortSide] pixels. */
    fun pan(dx: Float, dy: Float, shortSide: Int): OrbitCamera {
        val perPixel = 2 * distance * HALF_FOV_TANGENT / shortSide.coerceAtLeast(1)
        val view = rotation()
        val right = -dx * perPixel
        val up = dy * perPixel
        // Rows of the rotation are the camera's axes in the model's space.
        return copy(
            targetX = (targetX + view[0] * right + view[1] * up).coerceIn(-MAX_PAN, MAX_PAN),
            targetY = (targetY + view[4] * right + view[5] * up).coerceIn(-MAX_PAN, MAX_PAN),
            targetZ = (targetZ + view[8] * right + view[9] * up).coerceIn(-MAX_PAN, MAX_PAN),
        )
    }

    fun look(preset: CameraPreset) = copy(yaw = preset.yaw, pitch = preset.pitch, distance = homeDistance, targetX = 0f, targetY = 0f, targetZ = 0f)

    fun reset() = OrbitCamera(distance = homeDistance, orthographic = orthographic)

    fun viewMatrix(): FloatArray {
        val m = rotation()
        val x = targetX; val y = targetY; val z = targetZ
        m[12] = -(m[0] * x + m[4] * y + m[8] * z)
        m[13] = -(m[1] * x + m[5] * y + m[9] * z)
        m[14] = -(m[2] * x + m[6] * y + m[10] * z) - distance
        return m
    }

    fun projectionMatrix(width: Int, height: Int): FloatArray {
        val aspect = width.coerceAtLeast(1) / height.coerceAtLeast(1).toFloat()
        // The field of view belongs to the short side, so the model also fits on an upright phone.
        val halfHeight = HALF_FOV_TANGENT / minOf(aspect, 1f)
        val far = distance + FAR_MARGIN
        // The depth range follows the distance: a fixed one flickers on thin parts seen from afar.
        return if (orthographic) Matrices.orthographic(distance * halfHeight, aspect, distance - FAR_MARGIN, far)
        else Matrices.perspective(halfHeight, aspect, maxOf(distance * 0.02f, distance - FAR_MARGIN), far)
    }

    /** Direction to the viewer from the target, a unit vector. */
    fun direction(): FloatArray = rotation().let { floatArrayOf(it[2], it[6], it[10]) }

    /** Turn by [yaw] around the vertical axis, then by [pitch] around the horizontal one. */
    private fun rotation(): FloatArray {
        val a = Math.toRadians(yaw.toDouble()); val b = Math.toRadians(pitch.toDouble())
        val cy = cos(a).toFloat(); val sy = sin(a).toFloat(); val cp = cos(b).toFloat(); val sp = sin(b).toFloat()
        return floatArrayOf(cy, sp * sy, -cp * sy, 0f, 0f, cp, sp, 0f, sy, -sp * cy, cp * cy, 0f, 0f, 0f, 0f, 1f)
    }

    companion object {
        const val DEFAULT_DISTANCE = 1.9f

        /** Camera from which a model with these [Mesh.bounds] fits on the screen from every side. */
        fun framing(bounds: FloatArray): OrbitCamera {
            val sides = FloatArray(3) { bounds[it + 3] - bounds[it] }
            val longest = sides.max()
            if (!(longest > 0f) || longest.isInfinite()) return OrbitCamera()
            val radius = sqrt(sides.sumOf { (it / longest).toDouble() * (it / longest) }).toFloat() / 2
            return OrbitCamera(distance = radius / HALF_FOV_SINE)
        }

        private const val MIN_DISTANCE = 0.05f
        private const val MAX_DISTANCE = 20f
        private const val MAX_PAN = 2f
        private const val FAR_MARGIN = 4f

        /** Tangent of half of 45 degrees. */
        private const val HALF_FOV_TANGENT = 0.41421357f
        private const val HALF_FOV_SINE = 0.38268343f
    }
}
