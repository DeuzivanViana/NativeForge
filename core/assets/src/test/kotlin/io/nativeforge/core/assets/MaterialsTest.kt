package io.nativeforge.core.assets

import org.junit.Rule
import org.junit.rules.TemporaryFolder
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

class MaterialsTest {

    @get:Rule
    val temp = TemporaryFolder()

    private val image = byteArrayOf(1, 2, 3, 4)

    /** A GLB with one quad (positions, normals, uv, colors) and [image], completed by [json]. */
    private fun glb(json: String, quadIndices: ShortArray = shortArrayOf(0, 1, 2, 0, 2, 3)): ByteArray {
        val bin = ByteBuffer.allocate(48 + 32 + 12 + 4).order(ByteOrder.LITTLE_ENDIAN)
        floatArrayOf(0f, 0f, 0f, 1f, 0f, 0f, 1f, 1f, 0f, 0f, 1f, 0f).forEach { bin.putFloat(it) }
        floatArrayOf(0f, 1f, 1f, 1f, 1f, 0f, 0f, 0f).forEach { bin.putFloat(it) }
        quadIndices.forEach { bin.putShort(it) }
        bin.position(92); bin.put(image)
        val text = """{"asset":{"version":"2.0"},"buffers":[{"byteLength":96}],
            "bufferViews":[{"buffer":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":32},{"buffer":0,"byteOffset":80,"byteLength":12},{"buffer":0,"byteOffset":92,"byteLength":4}],
            "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":4,"type":"VEC2"},
              {"bufferView":2,"componentType":5123,"count":${quadIndices.size},"type":"SCALAR"},{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3"}],$json}"""
        val body = text.toByteArray().let { it + ByteArray((4 - it.size % 4) % 4) { ' '.code.toByte() } }
        return ByteBuffer.allocate(12 + 8 + body.size + 8 + 96).order(ByteOrder.LITTLE_ENDIAN)
            .putInt(0x46546C67).putInt(2).putInt(28 + body.size + 96)
            .putInt(body.size).putInt(0x4E4F534A).put(body).putInt(96).putInt(0x004E4942).put(bin.array()).array()
    }

    private val quad = """"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":2"""

    @Test
    fun `glb material with an embedded image`() {
        val mesh = GltfParser.parseGlb(
            glb(
                """"meshes":[{"name":"Crate","primitives":[{$quad,"material":0}]}],
                "materials":[{"name":"Wood","doubleSided":true,"alphaMode":"MASK","alphaCutoff":0.3,"normalTexture":{"index":0,"scale":0.5},"emissiveFactor":[1,0.5,0],
                  "extensions":{"KHR_materials_emissive_strength":{"emissiveStrength":2}},
                  "pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0.25,1],"metallicFactor":0.1,"roughnessFactor":0.7,"baseColorTexture":{"index":0}}}],
                "textures":[{"source":0,"sampler":0}],"samplers":[{"wrapS":33071,"wrapT":33648,"magFilter":9728}],"images":[{"name":"wood","mimeType":"image/png","bufferView":3}]""",
            ),
        )
        ModelLoader.validate(mesh)
        assertEquals(listOf(MeshPart("Crate", 0, 6, 0)), mesh.parts)
        val material = mesh.materials[0]
        assertEquals("Wood", material.name)
        assertEquals(listOf(1f, 0.5f, 0.25f, 1f), material.baseColor)
        assertEquals(0.1f to 0.7f, material.metallic to material.roughness)
        assertEquals(listOf(2f, 1f, 0f), material.emissive)
        assertEquals(AlphaMode.MASK to 0.3f, material.alphaMode to material.alphaCutoff)
        assertEquals(TextureRef(0, TextureWrap.CLAMP, TextureWrap.MIRROR, nearest = true), material.baseColorMap)
        assertEquals(0, material.normalMap?.texture)
        // Used twice, kept once.
        assertEquals(listOf("wood"), mesh.textures.map { it.name })
        assertContentEquals(image, mesh.textures[0].read())
        assertContentEquals(floatArrayOf(0f, 1f, 1f, 1f, 1f, 0f, 0f, 0f), mesh.texCoords)
    }

    @Test
    fun `gltf primitives without coordinates or colors line up with the ones that have them`() {
        val mesh = GltfParser.parseGlb(
            glb(
                """"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":2},{$quad},{"attributes":{"POSITION":0,"COLOR_0":3},"indices":2}]}]""",
            ),
        )
        ModelLoader.validate(mesh)
        assertEquals(12, mesh.vertexCount)
        assertEquals(24, mesh.texCoords!!.size)
        assertEquals(1f, mesh.texCoords[9])
        assertEquals(48, mesh.colors!!.size)
        assertEquals(-1, mesh.colors[0]) // white before the primitive with colors
        assertEquals(0, mesh.colors[33]) // its first vertex is black
        assertEquals(Material.VERTEX_COLORS, mesh.materials[mesh.parts.last().material])
    }

    @Test
    fun `gltf texture transform moves the coordinates`() {
        val mesh = GltfParser.parseGlb(
            glb(
                """"meshes":[{"primitives":[{$quad,"material":0}]}],"images":[{"bufferView":3}],"textures":[{"source":0}],
                "materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0,"extensions":{"KHR_texture_transform":{"offset":[0.5,0.25],"scale":[2,4]}}}}}]""",
            ),
        )
        assertContentEquals(floatArrayOf(0.5f, 4.25f, 2.5f, 4.25f, 2.5f, 0.25f, 0.5f, 0.25f), mesh.texCoords)
    }

    @Test
    fun `mirrored gltf nodes keep their faces and normals pointing out`() {
        val mesh = GltfParser.parseGlb(glb(""""nodes":[{"mesh":0,"scale":[-1,1,1]}],"scenes":[{"nodes":[0]}],"meshes":[{"primitives":[{$quad}]}]"""))
        assertEquals(1f, mesh.normals[2], 1e-5f)
        assertEquals(1f, Mesh.computeNormals(mesh.positions, mesh.indices)[2], 1e-5f)
    }

    @Test
    fun `gltf triangle strips and fans`() {
        val strip = GltfParser.parseGlb(glb(""""meshes":[{"primitives":[{$quad,"mode":5}]}]""", shortArrayOf(0, 1, 3, 2)))
        assertContentEquals(intArrayOf(0, 1, 3, 3, 1, 2), strip.indices)
        val fan = GltfParser.parseGlb(glb(""""meshes":[{"primitives":[{$quad,"mode":6}]}]""", shortArrayOf(0, 1, 2, 3)))
        assertContentEquals(intArrayOf(0, 1, 2, 0, 2, 3), fan.indices)
    }

    @Test
    fun `compressed gltf says so`() {
        val error = assertFailsWith<IllegalStateException> {
            GltfParser.parseGlb(glb(""""extensionsRequired":["KHR_draco_mesh_compression"],"meshes":[{"primitives":[{$quad}]}]"""))
        }
        assertTrue("Draco" in error.message!!)
    }

    @Test
    fun `gltf image view past the buffer is refused`() {
        val json = """"meshes":[{"primitives":[{$quad,"material":0}]}],"images":[{"bufferView":3}],"textures":[{"source":0}],
            "materials":[{"normalTexture":{"index":0}}]"""
        val bytes = glb(json)
        val text = String(bytes, Charsets.ISO_8859_1).replace("\"byteOffset\":92,\"byteLength\":4", "\"byteOffset\":92,\"byteLength\":9")
        assertFailsWith<IllegalArgumentException> { GltfParser.parseGlb(text.toByteArray(Charsets.ISO_8859_1)) }
    }

    @Test
    fun `obj with a material library and textures next to it`() {
        val folder = temp.newFolder("house")
        File(folder, "Textures").mkdirs()
        File(folder, "Textures/Brick Wall.PNG").writeBytes(image)
        File(folder, "my house.mtl").writeText(
            "newmtl walls\nKd 0 0 0\nNs 98\nmap_Kd -s 1 1 1 C:\\work\\brick wall.png\nmap_Bump -bm 0.5 lost_normal.png\n" +
                "newmtl glass\nKd 0.5 0.5 0.5\nd 0.4\n",
        )
        val model = File(folder, "house.obj")
        model.writeText(
            "mtllib my house.mtl\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 1 1\no wall\nusemtl walls\nf 1/1 2/2 3/3\n" +
                "o window\nusemtl glass\nf 1/1 3/3 4/2\no wall\nusemtl walls\nf 1 2 4\n",
        )
        val mesh = ModelLoader.load(model)
        // The wall goes on after the window, and is still one part.
        assertEquals(listOf("wall" to 2, "window" to 1), mesh.parts.map { it.name to it.triangleCount })
        val (walls, glass) = mesh.parts.map { mesh.materials[it.material] }
        assertEquals(listOf(1f, 1f, 1f, 1f), walls.baseColor)
        assertEquals(kotlin.math.sqrt(2f / 100f), walls.roughness, 1e-5f)
        assertContentEquals(image, mesh.textures[walls.baseColorMap!!.texture].read())
        assertEquals(listOf("lost_normal.png"), mesh.missingTextures)
        assertTrue(glass.translucent)
        assertEquals(0.214f, glass.baseColor[0], 1e-3f) // sRGB in the file, linear here
        // v counts from the bottom in OBJ files and from the top here.
        assertEquals(listOf(0f, 1f), mesh.texCoords!!.take(2))
    }

    @Test
    fun `obj texture seams do not break smooth normals`() {
        // Two faces of a roof share the ridge 2-3, with other texture coordinates on each side.
        val mesh = ObjParser.parse("v 0 0 0\nv 1 1 0\nv 1 1 1\nv 2 0 0\nvt 0 0\nvt 1 1\nf 1/1 3/1 2/1\nf 4/2 2/2 3/2\n")
        assertEquals(6, mesh.vertexCount)
        for (v in 0 until 6) if (mesh.positions[v * 3] == 1f) assertEquals(0f, mesh.normals[v * 3], 1e-5f)
    }

    @Test
    fun `obj vertex colors`() {
        val mesh = ObjParser.parse("v 0 0 0 1 0 0\nv 1 0 0 0 1 0\nv 0 1 0 0 0 1\nf 1 2 3\n")
        assertContentEquals(byteArrayOf(-1, 0, 0, -1, 0, -1, 0, -1, 0, 0, -1, -1), mesh.colors)
        assertNull(ObjParser.parse("v 0 0 0 1\nv 1 0 0 1\nv 0 1 0 1\nf 1 2 3\n").colors)
    }

    @Test
    fun `models with very many parts are grouped by material`() {
        val text = buildString {
            append("v 0 0 0\nv 1 0 0\nv 0 1 0\n")
            repeat(1000) { append("o part$it\nf 1 2 3\n") }
        }
        val mesh = ObjParser.parse(text)
        assertEquals(1, mesh.parts.size)
        assertEquals(1000, mesh.triangleCount)
    }

    @Test
    fun `ply with colors and texture coordinates per vertex`() {
        val ply = "ply\nformat ascii 1.0\ncomment TextureFile scan.png\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\n" +
            "property uchar red\nproperty uchar green\nproperty uchar blue\nproperty float s\nproperty float t\n" +
            "element face 1\nproperty uchar flags\nproperty list uchar int vertex_indices\nend_header\n0 0 0 255 0 0 0 0\n1 0 0 0 255 0 1 0\n0 1 0 0 0 255 0 1\n7 3 0 1 2\n"
        val plain = PlyParser.parse(ply.toByteArray())
        assertEquals(listOf<Byte>(-1, 0, 0, -1), plain.colors!!.take(4))
        assertContentEquals(floatArrayOf(0f, 1f, 1f, 1f, 0f, 0f), plain.texCoords)
        assertEquals(listOf("scan.png"), plain.missingTextures)
        val textured = PlyParser.parse(ply.toByteArray()) { TextureSource(it) { image } }
        ModelLoader.validate(textured)
        assertEquals(0, textured.materials[0].baseColorMap?.texture)
    }

    @Test
    fun `ply with texture coordinates per face corner`() {
        val ply = "ply\nformat ascii 1.0\ncomment TextureFile scan.png\nelement vertex 4\nproperty float x\nproperty float y\nproperty float z\n" +
            "element face 1\nproperty list uchar int vertex_indices\nproperty list uchar float texcoord\nend_header\n0 0 0\n1 0 0\n1 1 0\n0 1 0\n4 0 1 2 3 8 0 0 1 0 1 1 0 1\n"
        val mesh = PlyParser.parse(ply.toByteArray()) { TextureSource(it) { image } }
        ModelLoader.validate(mesh)
        assertEquals(6, mesh.vertexCount)
        assertContentEquals(floatArrayOf(0f, 1f, 1f, 1f, 1f, 0f, 0f, 1f, 1f, 0f, 0f, 0f), mesh.texCoords)
    }

    @Test
    fun `material and image names cannot leave the model's folder`() {
        val folder = temp.newFolder("project", "models")
        File(temp.root, "project/secret.png").writeBytes(image)
        val model = File(folder, "a.obj").apply { writeText("") }
        assertNull(ModelLoader.findFile(model, "../secret.png"))
        assertNull(ModelLoader.findFile(model, "/etc/hosts"))
        assertNull(ModelLoader.findFile(model, "textures/"))
        File(folder, "secret.png").writeBytes(image)
        assertEquals(File(folder, "secret.png").canonicalFile, assertNotNull(ModelLoader.findFile(model, "../secret.png")))
    }
}
