package io.nativeforge.core.project.model

import kotlinx.serialization.Serializable

/**
 * How a project looks in the IDE's project list: the badge's icon and colour. Stored in
 * `nativeforge.json` as ids ([ProjectIcon.id], [ProjectColor.id]) or [AUTO], not as enums, so a
 * file written by a newer IDE with an icon this one does not know still loads (as automatic).
 */
@Serializable
data class ProjectAppearance(
    val icon: String = AUTO,
    val color: String = AUTO,
) {
    /** The icon the user picked, or null for automatic (also for an unknown id). */
    val chosenIcon: ProjectIcon? get() = ProjectIcon.fromId(icon)

    /** The colour the user picked, or null for automatic: the theme colour of the runtime. */
    val chosenColor: ProjectColor? get() = ProjectColor.fromId(color)

    val isAutomatic: Boolean get() = chosenIcon == null && chosenColor == null

    /** The icon to draw: the chosen one, or the runtime's (terminal, layers, gamepad). */
    fun iconFor(runtime: RuntimeKind): ProjectIcon = chosenIcon ?: ProjectIcon.automaticFor(runtime)

    companion object {
        const val AUTO = "auto"

        /** An appearance from choices where null means automatic. */
        fun of(icon: ProjectIcon?, color: ProjectColor?): ProjectAppearance =
            ProjectAppearance(icon = icon?.id ?: AUTO, color = color?.id ?: AUTO)

        /**
         * One or two capital letters for [ProjectIcon.INITIALS]: the first letter of the first two
         * words of [name] (split at `_`, `-`, spaces, digits after letters and camelCase), or the
         * first two letters of a single word. "?" when the name has no letter or digit.
         */
        fun initials(name: String): String {
            val words = name
                .replace(Regex("([a-z])([A-Z])"), "$1 $2")
                .split(Regex("[^A-Za-z0-9]+"))
                .filter { it.isNotEmpty() }
            val letters = when {
                words.isEmpty() -> "?"
                words.size == 1 -> words[0].take(2)
                else -> "${words[0][0]}${words[1][0]}"
            }
            return letters.uppercase()
        }
    }
}

/** Icons offered for a project; the app maps each to a drawable. Order = order in the picker. */
enum class ProjectIcon(val id: String) {
    TERMINAL("terminal"),
    LAYERS("layers"),
    GAMEPAD("gamepad"),
    INITIALS("initials"),
    CODE("code"),
    CHIP("chip"),
    BUG("bug"),
    SCIENCE("science"),
    ROCKET("rocket"),
    CONTROLLER("controller"),
    CUBE("cube"),
    BRUSH("brush"),
    PALETTE("palette"),
    MUSIC("music"),
    CAMERA("camera"),
    GLOBE("globe"),
    DATABASE("database"),
    CALCULATOR("calculator"),
    WRENCH("wrench"),
    BOLT("bolt"),
    STAR("star"),
    HEART("heart"),
    TERRAIN("terrain"),
    SPEED("speed"),
    WIDGETS("widgets"),
    BOOK("book"),
    LOCK("lock"),
    PUZZLE("puzzle"),
    NFC("nfc"),
    BLUETOOTH("bluetooth"),
    FOLDER("folder"),
    ANDROID("android"),
    ;

    companion object {
        fun fromId(id: String): ProjectIcon? = entries.firstOrNull { it.id == id }

        /** The icon the project list has always used for each runtime. */
        fun automaticFor(runtime: RuntimeKind): ProjectIcon = when (runtime) {
            RuntimeKind.CONSOLE -> TERMINAL
            RuntimeKind.SDL3, RuntimeKind.SDL2 -> LAYERS
            RuntimeKind.NATIVE_ACTIVITY -> GAMEPAD
        }
    }
}

/**
 * Colours offered for a project: mid-tone hues that read on the dark and the light themes.
 * [argb] is an opaque 0xAARRGGBB value. Order = order in the picker.
 */
enum class ProjectColor(val id: String, val argb: Long) {
    BLUE("blue", 0xFF3B82F6),
    INDIGO("indigo", 0xFF6366F1),
    PURPLE("purple", 0xFFA855F7),
    PINK("pink", 0xFFEC4899),
    RED("red", 0xFFEF4444),
    ORANGE("orange", 0xFFF97316),
    AMBER("amber", 0xFFF59E0B),
    YELLOW("yellow", 0xFFEAB308),
    LIME("lime", 0xFF84CC16),
    GREEN("green", 0xFF22C55E),
    TEAL("teal", 0xFF14B8A6),
    CYAN("cyan", 0xFF06B6D4),
    GRAY("gray", 0xFF94A3B8),
    ;

    companion object {
        fun fromId(id: String): ProjectColor? = entries.firstOrNull { it.id == id }
    }
}
