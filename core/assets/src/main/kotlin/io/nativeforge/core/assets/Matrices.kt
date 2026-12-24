package io.nativeforge.core.assets

import kotlin.math.sqrt

/** Column-major 4×4 matrices, as glTF stores them and OpenGL takes them. */
object Matrices {
    fun identity() = floatArrayOf(1f, 0f, 0f, 0f, 0f, 1f, 0f, 0f, 0f, 0f, 1f, 0f, 0f, 0f, 0f, 1f)

    fun multiply(a: FloatArray, b: FloatArray, into: FloatArray = FloatArray(16)): FloatArray {
        for (col in 0..3) for (row in 0..3) {
            var sum = 0f
            for (k in 0..3) sum += a[k * 4 + row] * b[col * 4 + k]
            into[col * 4 + row] = sum
        }
        return into
    }

    /** Translation [t], rotation quaternion [r] (xyzw) and scale [s]. */
    fun compose(t: FloatArray, r: FloatArray, s: FloatArray): FloatArray {
        val (x, y, z, w) = r
        val m = floatArrayOf(
            1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0f,
            2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0f,
            2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0f,
            t[0], t[1], t[2], 1f,
        )
        for (col in 0..2) for (row in 0..2) m[col * 4 + row] *= s[col]
        return m
    }

    /** Volume the upper-left 3×3 scales by; negative when it mirrors. */
    fun determinant(m: FloatArray): Float =
        m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5])

    fun transformPoint(m: FloatArray, x: Float, y: Float, z: Float) = floatArrayOf(
        m[0] * x + m[4] * y + m[8] * z + m[12],
        m[1] * x + m[5] * y + m[9] * z + m[13],
        m[2] * x + m[6] * y + m[10] * z + m[14],
    )

    /** 3×3 matrix that keeps normals perpendicular to surfaces [m] scales unevenly or mirrors. */
    fun normalMatrix(m: FloatArray): FloatArray {
        val sign = if (determinant(m) < 0) -1f else 1f
        return floatArrayOf(
            sign * (m[5] * m[10] - m[6] * m[9]), sign * (m[8] * m[6] - m[4] * m[10]), sign * (m[4] * m[9] - m[8] * m[5]),
            sign * (m[9] * m[2] - m[1] * m[10]), sign * (m[0] * m[10] - m[8] * m[2]), sign * (m[8] * m[1] - m[0] * m[9]),
            sign * (m[1] * m[6] - m[5] * m[2]), sign * (m[4] * m[2] - m[0] * m[6]), sign * (m[0] * m[5] - m[4] * m[1]),
        )
    }

    /** [n] (3×3) applied to a direction, as a unit vector. */
    fun transformDirection(n: FloatArray, x: Float, y: Float, z: Float): FloatArray {
        val rx = n[0] * x + n[3] * y + n[6] * z
        val ry = n[1] * x + n[4] * y + n[7] * z
        val rz = n[2] * x + n[5] * y + n[8] * z
        val len = sqrt(rx * rx + ry * ry + rz * rz).takeIf { it > 1e-20f } ?: 1f
        return floatArrayOf(rx / len, ry / len, rz / len)
    }

    /** Perspective that sees [halfHeight] up and down at a distance of 1. */
    fun perspective(halfHeight: Float, aspect: Float, near: Float, far: Float): FloatArray {
        val f = 1f / halfHeight
        return floatArrayOf(f / aspect, 0f, 0f, 0f, 0f, f, 0f, 0f, 0f, 0f, (far + near) / (near - far), -1f, 0f, 0f, 2 * far * near / (near - far), 0f)
    }

    /** Parallel projection of a box [halfHeight] tall on each side of the axis. */
    fun orthographic(halfHeight: Float, aspect: Float, near: Float, far: Float): FloatArray = floatArrayOf(
        1f / (halfHeight * aspect), 0f, 0f, 0f, 0f, 1f / halfHeight, 0f, 0f, 0f, 0f, 2f / (near - far), 0f, 0f, 0f, (far + near) / (near - far), 1f,
    )
}
