package io.nativeforge.core.project.template

/** Files of the Kortavo example (`sdl3-kortavo`). Its folders are its architecture, so the project keeps them. */
internal object KortavoFiles {

    /** A folder of `src/`: [headers] are .h files alone, [sources] .cpp files alone, [modules] pairs of both. */
    private class Layer(
        val folder: String,
        val modules: List<String> = emptyList(),
        val headers: List<String> = emptyList(),
        val sources: List<String> = emptyList(),
    ) {
        val files: List<String>
            get() = (headers + modules).map { "src/$folder/$it.h" } + (modules + sources).map { "src/$folder/$it.cpp" }
    }

    // From the bottom up.
    private val layers = listOf(
        Layer(
            "base",
            modules = listOf("files", "job", "sha256", "text", "time"),
            headers = listOf("color", "pixels", "progress", "status", "threads"),
        ),
        Layer(
            "timeline",
            modules = listOf("animated", "easing", "project", "properties"),
            headers = listOf("clip", "look", "motion_path", "path"),
        ),
        Layer(
            "edit",
            modules = listOf(
                "curves", "cuts", "drawing", "editor", "markers", "operations", "placement", "points", "reversal",
                "snapping", "tracing",
            ),
        ),
        Layer(
            "captions",
            modules = listOf(
                "caption_track", "cue_layout", "languages", "speech_finder", "speech_model", "subtitle_file", "translation",
            ),
            headers = listOf("cue", "transcriber"),
        ),
        Layer(
            "speech",
            modules = listOf("whisper_transcriber"),
        ),
        Layer(
            "media",
            modules = listOf("exif"),
            headers = listOf("frame", "frame_provider", "media_library", "movie_writer"),
        ),
        Layer(
            "audio",
            modules = listOf("analysis", "mixer", "pcm_converter", "time_stretcher", "wav_file"),
        ),
        Layer(
            "render",
            modules = listOf("frame_plan", "scopes", "shape_source", "steady"),
            headers = listOf("catalog", "find_entry", "frame_painter"),
            sources = listOf(
                "artwork", "effects", "filters", "movements", "outlines", "shape_presets", "text_presets",
                "transitions",
            ),
        ),
        Layer(
            "storage",
            modules = listOf("preferences", "project_json", "project_store"),
        ),
        Layer(
            "engine",
            modules = listOf(
                "asset_previews", "exact_frames", "exporter", "light_copies", "motion_finder", "player", "preview_cache",
                "preview_frames", "reverser", "samples", "transcription",
            ),
            headers = listOf("devices", "solo"),
        ),
        Layer(
            "gl",
            modules = listOf("compositor", "hardware_texture", "objects", "shaders", "shape_bands"),
        ),
        Layer(
            "studio",
            modules = listOf(
                "beats", "captioning", "cover", "importer", "leveling", "outlining", "reversal", "saver", "session", "silence",
                "stabilizing", "stage", "worker",
            ),
            headers = listOf("phone", "tools"),
        ),
        Layer(
            "ui",
            modules = listOf(
                "app", "dialog", "editor_screen", "export_screen", "formats", "gestures", "home_screen", "painter", "panel",
                "preview_view", "property_view", "settings_view", "text_field", "timeline_view", "tool_bar", "touch_map",
            ),
            headers = listOf(
                "canvas", "desk", "export_choices", "frame_pace", "geometry", "icon", "input", "panels",
                "screen", "theme",
            ),
            sources = listOf(
                "caption_panels", "clip_panels", "effect_panel", "key_panel", "look_panels", "point_panel",
                "project_panels", "shape_panels",
                "text_panels", "utility_panel",
            ),
        ),
        Layer(
            "platform",
            modules = listOf(
                "android_codec", "egl_context", "font_book", "gl_canvas", "icon_art", "image_files", "pinch",
                "sdl_audio", "sdl_phone", "sdl_window", "text_artist",
            ),
            headers = listOf("mailbox", "platform_media", "sdl_handles"),
            sources = listOf(
                "android_media", "android_movie_writer", "android_phone", "desktop_media", "desktop_phone",
            ),
        ),
    )

    private val tests = listOf(
        "audio", "base", "captions", "edit", "engine", "layering", "media", "points", "render", "steady", "storage",
        "studio", "timeline", "ui",
    )

    val all: List<String> = listOf("README.md", "src/main.cpp") +
        listOf("ARCHITECTURE", "CAPTIONS").map { "docs/$it.md" } +
        layers.flatMap { it.files } +
        listOf("check.h", "fakes.h", "main.cpp", "samples.h").map { "tests/$it" } + tests.map { "tests/${it}_test.cpp" }
}
