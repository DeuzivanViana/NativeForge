package io.nativeforge.core.project.widget

import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectAppearance
import io.nativeforge.core.project.model.ProjectColor
import io.nativeforge.core.project.model.ProjectIcon
import io.nativeforge.core.project.model.RuntimeKind
import java.io.File

/**
 * What a project's home screen widget draws: the project's icon on its colour (the same
 * choices as the project list), or the custom image of [io.nativeforge.core.project.model.WidgetSettings].
 *
 * @property argb opaque 0xAARRGGBB colour of the icon's background.
 * @property image the custom image, already checked by [imageFile], or null to draw [icon].
 */
data class ProjectWidgetLook(
    val label: String,
    val icon: ProjectIcon,
    val initials: String,
    val argb: Long,
    val image: File?,
) {
    companion object {
        /** Larger images are not decoded for a widget (a launcher only shows ~200 px). */
        const val MAX_IMAGE_BYTES: Long = 8L * 1024 * 1024

        private val IMAGE_EXTENSIONS = setOf("png", "jpg", "jpeg", "webp")

        fun of(project: Project): ProjectWidgetLook {
            val config = project.config
            return ProjectWidgetLook(
                label = config.name,
                icon = config.appearance.iconFor(config.runtime),
                initials = ProjectAppearance.initials(config.name),
                argb = config.appearance.chosenColor?.argb ?: automaticColor(config.runtime).argb,
                image = imageFile(project),
            )
        }

        /**
         * The widget's custom image of [project], or null when it has none or the path is not
         * safe to read: outside the project, a symbolic link, missing, too large or not an image
         * file name. `nativeforge.json` can come from a cloned repository, so its path is not trusted.
         */
        fun imageFile(project: Project): File? {
            val path = project.config.widget.image ?: return null
            if (File(path).isAbsolute) return null
            val file = SafeFiles.resolveInside(project.root, path) ?: return null
            return file.takeIf {
                it.extension.lowercase() in IMAGE_EXTENSIONS &&
                    it.isFile &&
                    !SafeFiles.isSymlink(it) &&
                    it.length() in 1..MAX_IMAGE_BYTES
            }
        }

        /**
         * A widget lives on the launcher, outside the IDE's theme, so the automatic colour is a
         * fixed one per runtime, close to the theme colours the project list uses.
         */
        fun automaticColor(runtime: RuntimeKind): ProjectColor = when (runtime) {
            RuntimeKind.CONSOLE -> ProjectColor.GREEN
            RuntimeKind.SDL3, RuntimeKind.SDL2 -> ProjectColor.CYAN
            RuntimeKind.NATIVE_ACTIVITY -> ProjectColor.PURPLE
        }
    }
}
