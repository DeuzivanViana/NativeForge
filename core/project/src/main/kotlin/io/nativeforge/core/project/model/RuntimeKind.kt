package io.nativeforge.core.project.model

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/**
 * Determines how the compiled program is hosted when it runs.
 * Console programs are executables run inside a terminal; every other kind
 * is a shared library loaded by a host activity.
 */
@Serializable
enum class RuntimeKind(val producesSharedLibrary: Boolean) {
    /** Executable attached to a terminal (stdin/stdout). */
    @SerialName("console") CONSOLE(false),

    /** Shared library hosted by an SDL2 activity (entry point: SDL_main). */
    @SerialName("sdl2") SDL2(true),

    /** Shared library hosted by an SDL3 activity (entry point: SDL_main). */
    @SerialName("sdl3") SDL3(true),

    /**
     * Shared library exporting ANativeActivity_onCreate, usually via
     * android_native_app_glue. Used by raylib, SFML and raw OpenGL ES / EGL code.
     */
    @SerialName("native_activity") NATIVE_ACTIVITY(true),
}
