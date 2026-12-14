package io.nativeforge.core.project.model

import kotlinx.serialization.Serializable

/**
 * How the project's home screen widgets look, stored in `nativeforge.json` under `widget`.
 * By default a widget shows the project's icon and colour ([ProjectAppearance]).
 */
@Serializable
data class WidgetSettings(
    /**
     * An image file relative to the project root drawn instead of the project's icon, or null
     * for the icon. The IDE copies a picked image to [DEFAULT_IMAGE]; a path that leaves the
     * project, a link or a missing file falls back to the icon.
     */
    val image: String? = null,
) {
    companion object {
        /** Where the IDE stores an image picked for the widget, inside the project. */
        const val DEFAULT_IMAGE = "widget-icon.png"
    }
}
