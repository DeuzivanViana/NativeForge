package io.nativeforge.feature.assets.model

import androidx.annotation.StringRes
import io.nativeforge.feature.assets.R

/** What the surface shows. [code] is the value of `uMode` in the shader. */
internal enum class Shading(@StringRes val label: Int, val code: Int) {
    /** Everything the material has, lit by a small studio. */
    MATERIAL(R.string.assets_shading_material, 0),
    BASE_COLOR(R.string.assets_shading_base_color, 1),
    /** Plain surface and light, to judge the shape alone. */
    CLAY(R.string.assets_shading_clay, 2),
    NORMALS(R.string.assets_shading_normals, 3),
    ROUGHNESS(R.string.assets_shading_roughness, 4),
    METALLIC(R.string.assets_shading_metallic, 5),
    OCCLUSION(R.string.assets_shading_occlusion, 6),
    /** Colored squares over the texture coordinates: stretching and seams show at once. */
    UV(R.string.assets_shading_uv, 7),
    /** Front of the triangles in blue and back in red: finds faces that point the wrong way. */
    FACES(R.string.assets_shading_faces, 8),
    /** Only edges, also the ones behind. */
    XRAY(R.string.assets_shading_xray, 0),
}

/** Linear gray levels behind the model. */
internal enum class Backdrop(@StringRes val label: Int, val gray: Float) {
    DARK(R.string.assets_backdrop_dark, 0.12f),
    GRAY(R.string.assets_backdrop_gray, 0.45f),
    LIGHT(R.string.assets_backdrop_light, 0.93f),
}

/** Settings of the model viewer. Immutable: the screen replaces it and the GL thread reads it. */
internal data class ModelViewOptions(
    val shading: Shading = Shading.MATERIAL,
    val wireframe: Boolean = false,
    val grid: Boolean = false,
    val boundingBox: Boolean = false,
    val orthographic: Boolean = false,
    val autoRotate: Boolean = false,
    /** The file's Z axis points up, as in CAD and 3D printing, instead of Y. */
    val zUp: Boolean = false,
    val backdrop: Backdrop = Backdrop.DARK,
    /** Turn of the lights around the model, in degrees. */
    val lightAngle: Float = 0f,
    /** Brightness in photographic stops. */
    val exposure: Float = 0f,
    /** Numbers of the parts that are not drawn. */
    val hiddenParts: Set<Int> = emptySet(),
)
