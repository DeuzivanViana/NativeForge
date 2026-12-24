package io.nativeforge.core.assets

import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.log10
import kotlin.math.pow
import kotlin.math.sqrt

/** Measurements and checks of a model, for the viewer's information panel. Lengths are in the file's units. */
data class MeshReport(
    val width: Float,
    val height: Float,
    val depth: Float,
    val surfaceArea: Double,
    /** Volume inside the surface, or null when it is open or was not checked. */
    val volume: Double?,
    /** Triangles without area: they draw nothing and upset physics and 3D printing. */
    val degenerateTriangles: Int,
    /** Edges that do not join exactly two triangles, or null when the model is too big to check. */
    val openEdges: Int?,
)

object MeshInspector {
    /** Larger models skip the edge check, which sorts three edges per triangle. */
    const val MAX_EDGE_CHECK_TRIANGLES = 500_000

    fun inspect(mesh: Mesh): MeshReport {
        val bounds = mesh.bounds()
        val p = mesh.positions
        var area = 0.0
        var volume = 0.0
        var degenerate = 0
        for (t in 0 until mesh.triangleCount) {
            val a = mesh.indices[t * 3] * 3; val b = mesh.indices[t * 3 + 1] * 3; val c = mesh.indices[t * 3 + 2] * 3
            val ux = (p[b] - p[a]).toDouble(); val uy = (p[b + 1] - p[a + 1]).toDouble(); val uz = (p[b + 2] - p[a + 2]).toDouble()
            val vx = (p[c] - p[a]).toDouble(); val vy = (p[c + 1] - p[a + 1]).toDouble(); val vz = (p[c + 2] - p[a + 2]).toDouble()
            val nx = uy * vz - uz * vy; val ny = uz * vx - ux * vz; val nz = ux * vy - uy * vx
            val doubled = sqrt(nx * nx + ny * ny + nz * nz)
            if (doubled == 0.0) degenerate++
            area += doubled / 2
            // Signed tetrahedron to the model's corner; the parts outside cancel out.
            volume += ((p[a] - bounds[0]) * nx + (p[a + 1] - bounds[1]) * ny + (p[a + 2] - bounds[2]) * nz) / 6
        }
        val open = if (mesh.triangleCount <= MAX_EDGE_CHECK_TRIANGLES) openEdges(mesh) else null
        return MeshReport(
            bounds[3] - bounds[0], bounds[4] - bounds[1], bounds[5] - bounds[2],
            area, abs(volume).takeIf { open == 0 && mesh.triangleCount > 0 }, degenerate, open,
        )
    }

    /** Side of a floor square, 1, 2 or 5 times a power of ten: about ten of them across [extent]. */
    fun gridStep(extent: Float): Float {
        if (!(extent > 0f) || extent.isInfinite()) return 1f
        val rough = extent / 10.0
        val power = 10.0.pow(floor(log10(rough) + 1e-6))
        val digit = rough / power
        return (power * if (digit < 1.5) 1 else if (digit < 3.5) 2 else if (digit < 7.5) 5 else 10).toFloat()
    }

    /** Vertices at the same place count as one: files split them at texture seams and hard edges. */
    private fun openEdges(mesh: Mesh): Int {
        val ids = weld(mesh.positions)
        val edges = LongArray(mesh.indices.size)
        var count = 0
        for (t in 0 until mesh.triangleCount) {
            val a = ids[mesh.indices[t * 3]]; val b = ids[mesh.indices[t * 3 + 1]]; val c = ids[mesh.indices[t * 3 + 2]]
            if (a == b || b == c || c == a) continue
            edges[count++] = edge(a, b); edges[count++] = edge(b, c); edges[count++] = edge(c, a)
        }
        edges.sort(0, count)
        var open = 0
        var i = 0
        while (i < count) {
            var end = i + 1
            while (end < count && edges[end] == edges[i]) end++
            if (end - i != 2) open++
            i = end
        }
        return open
    }

    private fun edge(a: Int, b: Int): Long = (minOf(a, b).toLong() shl 32) or maxOf(a, b).toLong()

    /** For each vertex, the first one at the same position. An open-addressing table, without an object per vertex. */
    private fun weld(p: FloatArray): IntArray {
        val count = p.size / 3
        val ids = IntArray(count)
        val table = IntArray(Integer.highestOneBit(maxOf(count, 8)) * 4) { -1 }
        val mask = table.size - 1
        for (v in 0 until count) {
            // Adding 0f turns -0 into 0, so both hash alike.
            var hash = (p[v * 3] + 0f).toRawBits() * 73856093 xor (p[v * 3 + 1] + 0f).toRawBits() * 19349663 xor (p[v * 3 + 2] + 0f).toRawBits() * 83492791
            hash = hash xor (hash ushr 15)
            var slot = hash and mask
            while (true) {
                val other = table[slot]
                if (other < 0) { table[slot] = v; ids[v] = v; break }
                if (p[other * 3] == p[v * 3] && p[other * 3 + 1] == p[v * 3 + 1] && p[other * 3 + 2] == p[v * 3 + 2]) { ids[v] = other; break }
                slot = (slot + 1) and mask
            }
        }
        return ids
    }
}
