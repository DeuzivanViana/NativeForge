package io.nativeforge.feature.assets.model

import android.app.Application
import android.content.ComponentName
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.test.assertIsEnabled
import androidx.compose.ui.test.assertIsNotEnabled
import androidx.compose.ui.test.assertIsSelected
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import io.nativeforge.core.assets.CameraPreset
import io.nativeforge.core.assets.Material
import io.nativeforge.core.assets.Mesh
import io.nativeforge.core.assets.MeshInspector
import io.nativeforge.core.assets.MeshPart
import io.nativeforge.core.assets.TextureSource
import io.nativeforge.core.ui.theme.NativeForgeTheme
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import kotlin.test.assertEquals

/** The menus under the model, without the OpenGL view. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi", application = Application::class)
class ModelToolsTest {
    @get:Rule val compose = createEmptyComposeRule()

    private var options by mutableStateOf(ModelViewOptions())
    private val looks = mutableListOf<CameraPreset>()

    private fun mesh(texCoords: FloatArray? = null) = Mesh(
        positions = floatArrayOf(0f, 0f, 0f, 2f, 0f, 0f, 0f, 1f, 0f),
        normals = floatArrayOf(0f, 0f, 1f, 0f, 0f, 1f, 0f, 0f, 1f),
        indices = intArrayOf(0, 1, 2, 2, 1, 0),
        texCoords = texCoords,
        materials = listOf(Material("Leather"), Material("Glass")),
        parts = listOf(MeshPart("Helmet", 0, 3, 0), MeshPart("Lenses", 3, 3, 1)),
        textures = listOf(TextureSource("leather.png") { ByteArray(0) }),
        missingTextures = listOf("lost.png"),
    )

    private fun show(mesh: Mesh = mesh()) {
        // The library's manifest has no activity; register one for the test.
        val app = ApplicationProvider.getApplicationContext<Application>()
        shadowOf(app.packageManager).addActivityIfNotPresent(ComponentName(app, ComponentActivity::class.java))
        ActivityScenario.launch(ComponentActivity::class.java).onActivity { activity ->
            activity.setContent {
                NativeForgeTheme {
                    ModelTools(
                        mesh, MeshInspector.inspect(mesh), textures = mapOf(0 to TextureStatus(4096, 2048)),
                        options = options, onOptions = { options = it }, onLook = { looks += it }, onReset = {},
                    )
                }
            }
        }
    }

    private fun tap(text: String) = compose.onNodeWithText(text).performClick()

    @Test fun `the view menu changes what the surface shows`() {
        show()
        tap("View")
        tap("Roughness")
        assertEquals(Shading.ROUGHNESS, options.shading)
        compose.onNodeWithText("Roughness").assertIsSelected()
        compose.onNodeWithText("Wireframe").performScrollTo().performClick()
        assertEquals(true, options.wireframe)
        // Tapping the open menu closes it.
        tap("View")
        compose.onNodeWithText("Roughness").assertDoesNotExist()
    }

    @Test fun `the UV view needs texture coordinates`() {
        show()
        tap("View")
        compose.onNodeWithText("UV checker").assertIsNotEnabled()
    }

    @Test fun `the UV view is offered to models that have them`() {
        show(mesh(texCoords = FloatArray(6)))
        tap("View")
        compose.onNodeWithText("UV checker").assertIsEnabled()
    }

    @Test fun `the scene menu turns the camera and the axes`() {
        show()
        tap("Scene")
        tap("Top")
        tap("Z axis up")
        assertEquals(listOf(CameraPreset.TOP), looks)
        assertEquals(true, options.zUp)
    }

    @Test fun `parts are hidden, shown alone and shown again`() {
        show()
        tap("Parts")
        tap("Lenses")
        assertEquals(setOf(1), options.hiddenParts)
        compose.onAllNodesWithText("Only this")[1].performClick()
        assertEquals(setOf(0), options.hiddenParts)
        tap("Show all")
        assertEquals(emptySet(), options.hiddenParts)
    }

    @Test fun `the information lists sizes, problems and textures`() {
        show()
        tap("Info")
        for (text in listOf("leather.png", "4096 × 2048", "lost.png", "Not found")) compose.onNodeWithText(text).assertExists()
    }
}
