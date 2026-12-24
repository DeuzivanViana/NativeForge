package io.nativeforge.core.assets

import kotlin.math.abs
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** Camera, measurements and texture memory of the model viewer. */
class ModelViewTest {

    private val cube = ObjParser.parse(
        "v 0 0 0\nv 2 0 0\nv 2 3 0\nv 0 3 0\nv 0 0 4\nv 2 0 4\nv 2 3 4\nv 0 3 4\n" +
            "f 1 4 3 2\nf 5 6 7 8\nf 1 2 6 5\nf 3 4 8 7\nf 2 3 7 6\nf 1 5 8 4\n",
    )

    @Test
    fun `a closed box is measured`() {
        val report = MeshInspector.inspect(cube)
        assertEquals(listOf(2f, 3f, 4f), listOf(report.width, report.height, report.depth))
        assertEquals(52.0, report.surfaceArea, 1e-6)
        assertEquals(24.0, report.volume!!, 1e-6)
        assertEquals(0, report.openEdges)
        assertEquals(0, report.degenerateTriangles)
    }

    @Test
    fun `split vertices still join, holes and flat triangles are counted`() {
        val soup = Mesh.of(FloatArray(cube.indices.size * 3) { cube.positions[cube.indices[it / 3] * 3 + it % 3] }, IntArray(cube.indices.size) { it })
        assertEquals(0, MeshInspector.inspect(soup).openEdges)
        val open = MeshInspector.inspect(Mesh.of(cube.positions, cube.indices.copyOf(cube.indices.size - 6) + intArrayOf(0, 0, 1)))
        assertEquals(4, open.openEdges)
        assertEquals(1, open.degenerateTriangles)
        assertNull(open.volume)
    }

    private fun OrbitCamera.see(x: Float, y: Float, z: Float) = Matrices.transformPoint(viewMatrix(), x, y, z)

    @Test
    fun `presets look from their side`() {
        val directions = CameraPreset.entries.associateWith { OrbitCamera().look(it).direction().map { v -> Math.round(v) } }
        assertEquals(listOf(0, 0, 1), directions[CameraPreset.FRONT])
        assertEquals(listOf(0, 0, -1), directions[CameraPreset.BACK])
        assertEquals(listOf(-1, 0, 0), directions[CameraPreset.LEFT])
        assertEquals(listOf(1, 0, 0), directions[CameraPreset.RIGHT])
        assertEquals(listOf(0, 1, 0), directions[CameraPreset.TOP])
        assertEquals(listOf(0, -1, 0), directions[CameraPreset.BOTTOM])
    }

    @Test
    fun `panning moves the model with the finger from any angle`() {
        val camera = OrbitCamera(yaw = 70f, pitch = -35f, distance = 3f)
        val moved = camera.pan(100f, 50f, shortSide = 1000).see(0f, 0f, 0f)
        // At the target's distance the short side sees this much, so 100 of 1000 pixels are a tenth of it.
        val side = 2 * 3f * 0.41421357f
        assertEquals(side * 0.1f, moved[0], 1e-4f)
        assertEquals(-side * 0.05f, moved[1], 1e-4f)
        assertEquals(-3f, moved[2], 1e-4f)
    }

    @Test
    fun `both projections show the target at the same size`() {
        for (orthographic in listOf(false, true)) {
            val camera = OrbitCamera(yaw = 0f, pitch = 0f, distance = 2f, orthographic = orthographic)
            val clip = Matrices.multiply(camera.projectionMatrix(500, 1000), camera.viewMatrix())
            val p = floatArrayOf(0f, 0.5f, 0f, 1f)
            val y = (0..3).sumOf { (clip[it * 4 + 1] * p[it]).toDouble() } / (0..3).sumOf { (clip[it * 4 + 3] * p[it]).toDouble() }
            assertEquals(0.3017767, y, 1e-4) // the short side is half of the long one
        }
    }

    @Test
    fun `gestures stay within limits`() {
        var camera = OrbitCamera()
        repeat(100) { camera = camera.orbit(77f, 40f).zoom(1.5f).pan(500f, 500f, 100) }
        assertEquals(90f, camera.pitch)
        assertTrue(abs(camera.yaw) < 360f && camera.distance > 0f && abs(camera.targetX) <= 2f)
        assertEquals(OrbitCamera(orthographic = true), camera.copy(orthographic = true).reset())
    }

    @Test
    fun `the whole model fits from any side at first and after a reset`() {
        val home = OrbitCamera.framing(floatArrayOf(-10f, 0f, 5f, 10f, 40f, 15f))
        for (yaw in 0..340 step 20) {
            val camera = home.orbit(yaw.toFloat(), 25f)
            val clip = Matrices.multiply(camera.projectionMatrix(500, 1000), camera.viewMatrix())
            for (corner in 0..7) {
                val p = floatArrayOf(if (corner and 1 == 0) -0.25f else 0.25f, if (corner and 2 == 0) -0.5f else 0.5f, if (corner and 4 == 0) -0.125f else 0.125f, 1f)
                val (x, y, _, w) = (0..3).map { row -> (0..3).sumOf { (clip[it * 4 + row] * p[it]).toDouble() } }
                assertTrue(abs(x / w) <= 1.0 && abs(y / w) <= 1.0, "corner $corner at $yaw degrees")
            }
        }
        assertEquals(home, home.zoom(3f).pan(5f, 5f, 100).orbit(1f, 1f).reset())
    }

    @Test
    fun `grid squares have round sizes`() {
        assertEquals(0.1f, MeshInspector.gridStep(1f), 1e-6f)
        assertEquals(20f, MeshInspector.gridStep(180f), 1e-4f)
        assertEquals(0.005f, MeshInspector.gridStep(0.04f), 1e-7f)
        assertEquals(1f, MeshInspector.gridStep(0f))
    }

    @Test
    fun `textures share a fixed amount of memory`() {
        assertEquals(2048, TextureBudget.maxSide(4))
        assertEquals(1024, TextureBudget.maxSide(15))
        assertEquals(256, TextureBudget.maxSide(10_000))
        assertEquals(1, TextureBudget.sampleSize(1024, 512, 1024))
        assertEquals(4, TextureBudget.sampleSize(4096, 1000, 1024))
    }
}
