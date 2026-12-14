package io.nativeforge.core.project.widget

import io.nativeforge.core.project.ProjectJson
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectAppearance
import io.nativeforge.core.project.model.ProjectColor
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.ProjectIcon
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.model.WidgetSettings
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class ProjectWidgetLookTest {
    private val root: File = Files.createTempDirectory("nf-widget-look").toFile().canonicalFile

    private fun project(
        runtime: RuntimeKind = RuntimeKind.CONSOLE,
        appearance: ProjectAppearance = ProjectAppearance(),
        image: String? = null,
    ) = Project(root, ProjectConfig(name = "space_shooter", runtime = runtime, appearance = appearance, widget = WidgetSettings(image)))

    @Test
    fun `older project files load without a widget image`() {
        val old = ProjectJson.decodeFromString(ProjectConfig.serializer(), """{"name":"game"}""")
        assertNull(old.widget.image)
    }

    @Test
    fun `the widget follows the project's icon and colour`() {
        val look = ProjectWidgetLook.of(project(appearance = ProjectAppearance.of(ProjectIcon.ROCKET, ProjectColor.ORANGE)))
        assertEquals("space_shooter", look.label)
        assertEquals(ProjectIcon.ROCKET, look.icon)
        assertEquals(ProjectColor.ORANGE.argb, look.argb)
        assertEquals("SS", look.initials)
        assertNull(look.image)
    }

    @Test
    fun `automatic appearance picks the runtime's icon and a fixed colour per runtime`() {
        val console = ProjectWidgetLook.of(project(RuntimeKind.CONSOLE))
        val sdl = ProjectWidgetLook.of(project(RuntimeKind.SDL3))
        val native = ProjectWidgetLook.of(project(RuntimeKind.NATIVE_ACTIVITY))
        assertEquals(ProjectIcon.TERMINAL, console.icon)
        assertEquals(ProjectIcon.LAYERS, sdl.icon)
        assertEquals(ProjectIcon.GAMEPAD, native.icon)
        assertEquals(3, setOf(console.argb, sdl.argb, native.argb).size)
        assertTrue(listOf(console, sdl, native).all { it.argb ushr 24 == 0xFFL })
    }

    @Test
    fun `a custom image inside the project is used`() {
        File(root, "widget-icon.png").writeBytes(byteArrayOf(1, 2, 3))
        val look = ProjectWidgetLook.of(project(image = "widget-icon.png"))
        assertEquals(File(root, "widget-icon.png"), look.image)
    }

    @Test
    fun `an image outside the project, missing or not an image falls back to the icon`() {
        val outside = File(root.parentFile, "secret-${System.nanoTime()}.png").apply { writeBytes(byteArrayOf(1)) }
        File(root, "notes.txt").writeText("hi")
        assertNull(ProjectWidgetLook.of(project(image = "../${outside.name}")).image)
        assertNull(ProjectWidgetLook.of(project(image = outside.path)).image)
        assertNull(ProjectWidgetLook.of(project(image = "missing.png")).image)
        assertNull(ProjectWidgetLook.of(project(image = "notes.txt")).image)
        assertNull(ProjectWidgetLook.of(project(image = "")).image)
    }

    @Test
    fun `a symbolic link is not followed`() {
        val target = File(root, "real.png").apply { writeBytes(byteArrayOf(1)) }
        val link = File(root, "link.png")
        val made = runCatching { Files.createSymbolicLink(link.toPath(), target.toPath()) }.isSuccess
        if (made) assertNull(ProjectWidgetLook.of(project(image = "link.png")).image)
    }

    @Test
    fun `a huge image is refused`() {
        java.io.RandomAccessFile(File(root, "huge.png"), "rw").use { it.setLength(ProjectWidgetLook.MAX_IMAGE_BYTES + 1) }
        assertNull(ProjectWidgetLook.of(project(image = "huge.png")).image)
    }
}
