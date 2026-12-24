package io.nativeforge.feature.assets.model

import android.opengl.GLES30
import android.opengl.GLSurfaceView
import io.nativeforge.core.assets.AlphaMode
import io.nativeforge.core.assets.Material
import io.nativeforge.core.assets.Matrices
import io.nativeforge.core.assets.Mesh
import io.nativeforge.core.assets.MeshInspector
import io.nativeforge.core.assets.MeshPart
import io.nativeforge.core.assets.OrbitCamera
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.cos
import kotlin.math.pow
import kotlin.math.sin

/**
 * Draws a [Mesh] with its materials (OpenGL ES 3). It only draws when asked: [requestFrame] is
 * called while images are still waiting to be loaded.
 */
internal class ModelRenderer(
    private val mesh: Mesh,
    private val decode: TextureDecoder,
    private val requestFrame: () -> Unit,
    private val onTexture: (index: Int, status: TextureStatus) -> Unit,
    private val onError: (message: String) -> Unit,
) : GLSurfaceView.Renderer {
    private val bounds = mesh.bounds()

    @Volatile var camera = OrbitCamera.framing(bounds)
    @Volatile var options = ModelViewOptions()

    private val extent = (0..2).maxOf { bounds[it + 3] - bounds[it] }.takeIf { it > 0f && it.isFinite() } ?: 1f

    /** Middle of each part on the model's scale, to draw translucent ones from back to front. */
    private val centers = mesh.parts.associateWith(::centerOf)
    private val solid = mesh.parts.filter { !mesh.materials[it.material].translucent }
    private val translucent = mesh.parts - solid.toSet()
    private val partNumbers = mesh.parts.withIndex().associate { (index, part) -> part to index }

    private var width = 1
    private var height = 1
    private var ready = false
    private lateinit var surface: Program
    private lateinit var lines: Program
    private lateinit var gpuMesh: GpuMesh
    private lateinit var textures: GpuTextures
    private var guidesZUp: Boolean? = null
    private var grid: GuideLines? = null
    private var box: GuideLines? = null

    /** Also called after Android took the GL context away: everything is made again. */
    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        ready = false
        runCatching {
            surface = Program(ModelShaders.SURFACE_VERTEX, ModelShaders.SURFACE_FRAGMENT)
            lines = Program(ModelShaders.LINE_VERTEX, ModelShaders.LINE_FRAGMENT)
            gpuMesh = GpuMesh(mesh)
            textures = GpuTextures(mesh, decode, onTexture)
            surface.use()
            SAMPLERS.forEachIndexed { unit, name -> GLES30.glUniform1i(surface[name], unit) }
            GLES30.glDepthFunc(GLES30.GL_LEQUAL)
            GLES30.glBlendFunc(GLES30.GL_ONE, GLES30.GL_ONE_MINUS_SRC_ALPHA)
            guidesZUp = null; grid = null; box = null
            ready = true
        }.onFailure { onError(it.message ?: it.javaClass.simpleName) }
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        this.width = width
        this.height = height
        GLES30.glViewport(0, 0, width, height)
    }

    override fun onDrawFrame(gl: GL10?) {
        val options = options
        val camera = camera.copy(orthographic = options.orthographic)
        val gray = options.backdrop.gray
        GLES30.glClearColor(gray, gray, gray * 1.03f, 1f)
        GLES30.glDepthMask(true)
        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT or GLES30.GL_DEPTH_BUFFER_BIT)
        if (!ready) return
        GLES30.glEnable(GLES30.GL_DEPTH_TEST)

        val model = modelMatrix(options.zUp)
        val viewProjection = Matrices.multiply(camera.projectionMatrix(width, height), camera.viewMatrix())
        val mvp = Matrices.multiply(viewProjection, model)
        val visible = { part: MeshPart -> partNumbers.getValue(part) !in options.hiddenParts }

        if (options.shading != Shading.XRAY) drawSurfaces(options, camera, model, mvp, visible)
        GLES30.glEnable(GLES30.GL_BLEND)
        drawGuides(options, viewProjection)
        if (options.wireframe || options.shading == Shading.XRAY) {
            lines.use()
            GLES30.glUniformMatrix4fv(lines["uMvp"], 1, false, mvp, 0)
            val dark = options.backdrop == Backdrop.LIGHT
            GLES30.glUniform4f(lines["uTint"], if (dark) 0.05f else 0.45f, if (dark) 0.25f else 0.85f, if (dark) 0.45f else 1f, if (options.shading == Shading.XRAY) 0.16f else 0.35f)
            GLES30.glDepthMask(false)
            gpuMesh.drawEdges(mesh.parts.filter(visible))
        }
        GLES30.glDisable(GLES30.GL_BLEND)

        if (textures.loadNext()) requestFrame()
    }

    private fun drawSurfaces(options: ModelViewOptions, camera: OrbitCamera, model: FloatArray, mvp: FloatArray, visible: (MeshPart) -> Boolean) {
        surface.use()
        GLES30.glUniformMatrix4fv(surface["uMvp"], 1, false, mvp, 0)
        GLES30.glUniformMatrix4fv(surface["uModel"], 1, false, model, 0)
        GLES30.glUniform1i(surface["uMode"], options.shading.code)
        GLES30.glUniform1f(surface["uExposure"], 2f.pow(options.exposure))
        // The lights follow the viewer around the model, so the side in view is never dark.
        val turn = Math.toRadians((camera.yaw + options.lightAngle).toDouble())
        GLES30.glUniform2f(surface["uLightTurn"], cos(turn).toFloat(), sin(turn).toFloat())
        val toEye = camera.direction()
        if (camera.orthographic) {
            GLES30.glUniform4f(surface["uEye"], toEye[0], toEye[1], toEye[2], 0f)
        } else {
            val d = camera.distance
            GLES30.glUniform4f(surface["uEye"], camera.targetX + toEye[0] * d, camera.targetY + toEye[1] * d, camera.targetZ + toEye[2] * d, 1f)
        }

        // Surfaces step back a little, so that the edges drawn over them are not cut.
        GLES30.glEnable(GLES30.GL_POLYGON_OFFSET_FILL)
        GLES30.glPolygonOffset(1f, 1f)
        // The analysis views show glass like everything else.
        val blend = options.shading == Shading.MATERIAL
        gpuMesh.drawTriangles((if (blend) solid else mesh.parts).filter(visible)) { applyMaterial(mesh.materials[it.material], options.shading, blend = false) }
        if (blend && translucent.isNotEmpty()) {
            GLES30.glEnable(GLES30.GL_BLEND)
            GLES30.glDepthMask(false)
            val sorted = translucent.filter(visible).sortedBy { part ->
                val c = centers.getValue(part)
                val p = Matrices.transformPoint(model, c[0], c[1], c[2])
                p[0] * toEye[0] + p[1] * toEye[1] + p[2] * toEye[2]
            }
            gpuMesh.drawTriangles(sorted) { applyMaterial(mesh.materials[it.material], options.shading, blend = true) }
            GLES30.glDepthMask(true)
        }
        GLES30.glDisable(GLES30.GL_POLYGON_OFFSET_FILL)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
    }

    private fun applyMaterial(material: Material, shading: Shading, blend: Boolean) {
        if (material.doubleSided || shading == Shading.FACES) GLES30.glDisable(GLES30.GL_CULL_FACE) else GLES30.glEnable(GLES30.GL_CULL_FACE)
        val (r, g, b, a) = material.baseColor
        GLES30.glUniform4f(surface["uBaseColor"], r, g, b, a)
        GLES30.glUniform3f(surface["uEmissive"], material.emissive[0], material.emissive[1], material.emissive[2])
        GLES30.glUniform2f(surface["uSurface"], material.metallic, material.roughness)
        GLES30.glUniform1f(surface["uCutoff"], if (material.alphaMode == AlphaMode.MASK) material.alphaCutoff else 0f)
        GLES30.glUniform1f(surface["uTransmission"], material.transmission)
        GLES30.glUniform1i(surface["uUnlit"], if (material.unlit) 1 else 0)
        GLES30.glUniform1i(surface["uBlend"], if (blend) 1 else 0)
        textures.bind(0, material.baseColorMap, color = true)
        textures.bind(1, material.metallicRoughnessMap, color = false)
        val normals = textures.bind(2, material.normalMap, color = false)
        GLES30.glUniform1f(surface["uNormalScale"], if (normals) material.normalScale else 0f)
        val occlusion = textures.bind(3, material.occlusionMap, color = false)
        GLES30.glUniform1f(surface["uOcclusion"], if (occlusion) material.occlusionStrength else 0f)
        textures.bind(4, material.emissiveMap, color = true)
    }

    private fun drawGuides(options: ModelViewOptions, viewProjection: FloatArray) {
        if (!options.grid && !options.boundingBox) return
        if (guidesZUp != options.zUp) {
            grid?.delete(); box?.delete()
            val half = (0..2).map { (bounds[it + 3] - bounds[it]) / extent / 2 }
            val up = if (options.zUp) half[2] else half[1]
            grid = GuideLines.grid(-up, MeshInspector.gridStep(extent) / extent)
            box = GuideLines.box(half[0], up, if (options.zUp) half[1] else half[2])
            guidesZUp = options.zUp
        }
        lines.use()
        GLES30.glUniformMatrix4fv(lines["uMvp"], 1, false, viewProjection, 0)
        GLES30.glUniform4f(lines["uTint"], 1f, 1f, 1f, 1f)
        if (options.grid) grid?.draw()
        if (options.boundingBox) box?.draw()
    }

    /** Centers the model on the origin, scales it to one unit and stands it up. */
    private fun modelMatrix(zUp: Boolean): FloatArray {
        val s = 1f / extent
        val x = -(bounds[0] + bounds[3]) / 2 * s
        val y = -(bounds[1] + bounds[4]) / 2 * s
        val z = -(bounds[2] + bounds[5]) / 2 * s
        return if (zUp) floatArrayOf(s, 0f, 0f, 0f, 0f, 0f, -s, 0f, 0f, s, 0f, 0f, x, z, -y, 1f)
        else floatArrayOf(s, 0f, 0f, 0f, 0f, s, 0f, 0f, 0f, 0f, s, 0f, x, y, z, 1f)
    }

    private fun centerOf(part: MeshPart): FloatArray {
        val sum = DoubleArray(3)
        for (i in part.firstIndex until part.firstIndex + part.indexCount) {
            for (axis in 0..2) sum[axis] += mesh.positions[mesh.indices[i] * 3 + axis].toDouble()
        }
        return FloatArray(3) { (sum[it] / part.indexCount.coerceAtLeast(1)).toFloat() }
    }

    /** A linked shader program that remembers where its uniforms are. */
    private class Program(vertex: String, fragment: String) {
        private val id = GLES30.glCreateProgram()
        private val locations = HashMap<String, Int>()

        init {
            GLES30.glAttachShader(id, compile(GLES30.GL_VERTEX_SHADER, vertex))
            GLES30.glAttachShader(id, compile(GLES30.GL_FRAGMENT_SHADER, fragment))
            GLES30.glLinkProgram(id)
            val status = IntArray(1)
            GLES30.glGetProgramiv(id, GLES30.GL_LINK_STATUS, status, 0)
            check(status[0] != 0) { "OpenGL cannot link the viewer's shaders: ${GLES30.glGetProgramInfoLog(id)}" }
        }

        private fun compile(type: Int, source: String): Int {
            val shader = GLES30.glCreateShader(type)
            GLES30.glShaderSource(shader, source)
            GLES30.glCompileShader(shader)
            val status = IntArray(1)
            GLES30.glGetShaderiv(shader, GLES30.GL_COMPILE_STATUS, status, 0)
            check(status[0] != 0) { "OpenGL cannot compile the viewer's shaders: ${GLES30.glGetShaderInfoLog(shader)}" }
            return shader
        }

        fun use() = GLES30.glUseProgram(id)

        operator fun get(uniform: String): Int = locations.getOrPut(uniform) { GLES30.glGetUniformLocation(id, uniform) }
    }

    private companion object {
        /** Texture unit of each sampler: its place in the list. */
        val SAMPLERS = listOf("uBaseColorMap", "uSurfaceMap", "uNormalMap", "uOcclusionMap", "uEmissiveMap")
    }
}
