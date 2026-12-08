package io.nativeforge.core.assets

import org.junit.Rule
import org.junit.rules.TemporaryFolder
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.Base64
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue

/** Asset files come from projects cloned from anywhere: damaged or crafted ones must fail cleanly. */
class UntrustedAssetsTest {

    @get:Rule
    val temp = TemporaryFolder()

    private fun gltf(buffersJson: String, accessorsJson: String, nodesJson: String = """[{"mesh":0}]""", scenesJson: String = """[{"nodes":[0]}]""") = """
        {"asset":{"version":"2.0"},"scene":0,"scenes":$scenesJson,"nodes":$nodesJson,
         "meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],
         "buffers":$buffersJson,
         "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],
         "accessors":$accessorsJson}
    """.trimIndent()

    private fun triangleBuffer(indices: ShortArray = shortArrayOf(0, 1, 2)): String {
        val data = ByteBuffer.allocate(36 + 6).order(ByteOrder.LITTLE_ENDIAN)
        floatArrayOf(0f, 0f, 0f, 1f, 0f, 0f, 0f, 1f, 0f).forEach { data.putFloat(it) }
        indices.forEach { data.putShort(it) }
        return """[{"byteLength":42,"uri":"data:application/octet-stream;base64,${Base64.getEncoder().encodeToString(data.array())}"}]"""
    }

    private val goodAccessors =
        """[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}]"""

    @Test
    fun `gltf index past the vertices is refused instead of reaching OpenGL`() {
        val error = assertFailsWith<IllegalArgumentException> {
            GltfParser.parseGltf(gltf(triangleBuffer(shortArrayOf(0, 1, 7)), goodAccessors)) { error("none") }
        }
        assertTrue(error.message!!.contains("index"), error.message)
    }

    @Test
    fun `gltf accessor reading past its buffer is refused`() {
        val accessors = """[{"bufferView":0,"componentType":5126,"count":300,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}]"""
        assertFailsWith<IllegalArgumentException> { GltfParser.parseGltf(gltf(triangleBuffer(), accessors)) { error("none") } }
    }

    @Test
    fun `gltf accessor with a huge count fails before allocating`() {
        val accessors = """[{"componentType":5126,"count":2000000000,"type":"MAT4"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}]"""
        assertFailsWith<IllegalArgumentException> { GltfParser.parseGltf(gltf(triangleBuffer(), accessors)) { error("none") } }
    }

    @Test
    fun `gltf node graph that names the same children over and over stops`() {
        // Every node lists the next one twice: 2^60 paths through 60 nodes.
        val nodes = (0 until 60).joinToString(",", "[", "]") { i -> if (i == 59) """{"mesh":0}""" else """{"children":[${i + 1},${i + 1}]}""" }
        val started = System.nanoTime()
        assertFailsWith<IllegalArgumentException> { GltfParser.parseGltf(gltf(triangleBuffer(), goodAccessors, nodes)) { error("none") } }
        assertTrue(System.nanoTime() - started < 10_000_000_000L)
    }

    @Test
    fun `gltf external buffers stay in the model's folder`() {
        val models = temp.newFolder("project", "models")
        val model = File(models, "a.gltf").apply { writeText("{}") }
        File(models, "a.bin").writeBytes(ByteArray(4))
        File(models, "sub").mkdirs()
        File(models, "sub/b.bin").writeBytes(ByteArray(4))
        File(temp.root, "project/secret.bin").writeBytes(ByteArray(4))

        assertEquals(File(models, "a.bin").canonicalFile, ModelLoader.externalBuffer(model, "a.bin"))
        assertEquals(File(models, "sub/b.bin").canonicalFile, ModelLoader.externalBuffer(model, "sub/b.bin"))
        for (uri in listOf("../secret.bin", "/dev/zero", "../../../../../../dev/zero", "sub/../../secret.bin", "file:///etc/hosts", "sub", "missing.bin")) {
            assertFailsWith<IllegalArgumentException>(uri) { ModelLoader.externalBuffer(model, uri) }
        }
    }

    @Test
    fun `gltf model naming a device file as its buffer fails`() {
        val model = File(temp.newFolder("m"), "a.gltf")
        model.writeText(gltf("""[{"byteLength":42,"uri":"../../../../../../../../dev/zero"}]""", goodAccessors))
        assertFailsWith<IllegalArgumentException> { ModelLoader.load(model) }
    }

    @Test
    fun `file reads are bounded`() {
        val file = temp.newFile("big.stl").apply { writeBytes(ByteArray(2048)) }
        assertEquals(2048, ModelLoader.readLimited(file, 4096).size)
        assertFailsWith<IllegalArgumentException> { ModelLoader.readLimited(file, 1024) }
        assertFailsWith<IllegalArgumentException> { ModelLoader.readLimited(temp.root, 1024) }
    }

    @Test
    fun `ply with absurd counts fails before allocating`() {
        val ply = "ply\nformat ascii 1.0\nelement vertex 2000000000\nproperty float x\nproperty float y\nproperty float z\n" +
            "element face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n"
        assertFailsWith<IllegalArgumentException> { PlyParser.parse(ply.toByteArray()) }
        val face = "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\n" +
            "element face 1\nproperty list int int vertex_indices\nend_header\n0 0 0\n1 0 0\n0 1 0\n2000000000 0 1 2\n"
        assertFailsWith<IllegalArgumentException> { PlyParser.parse(face.toByteArray()) }
    }

    @Test
    fun `ply face naming a missing vertex is caught by validation`() {
        val ply = "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\n" +
            "element face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n1 0 0\n0 1 0\n3 0 1 9\n"
        val mesh = PlyParser.parse(ply.toByteArray())
        assertFailsWith<IllegalArgumentException> { ModelLoader.validate(mesh) }
    }

    @Test
    fun `valid meshes pass validation`() {
        ModelLoader.validate(ObjParser.parse("v 0 0 0\nv 1 0 0\nv 1 1 0\nf 1 2 3\n"))
    }

    @Test
    fun `negative indices do not break normal computation`() {
        val normals = Mesh.computeNormals(floatArrayOf(0f, 0f, 0f, 1f, 0f, 0f, 0f, 1f, 0f), intArrayOf(0, -1, 2))
        assertEquals(9, normals.size)
    }

    @Test
    fun `tiny rle tga claiming a huge image fails before allocating`() {
        val header = ByteArray(18)
        header[2] = 10 // RLE true-color
        header[12] = 0x00; header[13] = 0x10 // width 4096
        header[14] = 0x00; header[15] = 0x10 // height 4096
        header[16] = 32
        assertFailsWith<IllegalArgumentException> { TgaDecoder.decode(header + byteArrayOf(0x7F, 1, 2, 3, 4)) }
        header[12] = 0x00; header[13] = 0x40 // 16384 x 4096: over the pixel limit
        assertFailsWith<IllegalArgumentException> { TgaDecoder.decode(header + ByteArray(1024)) }
    }

    @Test
    fun `small rle tga still decodes`() {
        val header = ByteArray(18)
        header[2] = 10
        header[12] = 2; header[14] = 1; header[16] = 24
        val image = TgaDecoder.decode(header + byteArrayOf(0x81.toByte(), 0x10, 0x20, 0x30))
        assertEquals(2, image.width)
        assertEquals(0xFF302010.toInt(), image.argb[1])
    }
}
