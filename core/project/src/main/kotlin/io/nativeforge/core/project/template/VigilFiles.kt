package io.nativeforge.core.project.template

/** Files of the Vigil example (`sdl3-vigil`). Its folders are its architecture, so the project keeps them. */
internal object VigilFiles {

    /** A folder: [headers] are .h files alone, [sources] .cpp files alone, [modules] pairs of both. */
    private class Layer(
        val folder: String,
        val modules: List<String> = emptyList(),
        val headers: List<String> = emptyList(),
        val sources: List<String> = emptyList(),
    ) {
        val files: List<String>
            get() = (headers + modules).map { "$folder/$it.h" } + (modules + sources).map { "$folder/$it.cpp" }
    }

    private val layers = listOf(
        Layer(
            "src/base",
            headers = listOf("clock", "json"),
        ),
        Layer(
            "src/security",
            modules = listOf("access", "crypto", "identity"),
            headers = listOf("key_vault"),
        ),
        Layer(
            "src/media",
            modules = listOf("picture", "video"),
        ),
        Layer(
            "src/storage",
            modules = listOf("clip", "clip_store", "journal", "sealed_file", "settings"),
        ),
        Layer(
            "src/net",
            modules = listOf("address", "http", "tls_server"),
        ),
        Layer(
            "src/watch",
            modules = listOf("device_link", "drawn_camera", "guard", "local_analyzer", "pairing_desk", "recorder"),
            headers = listOf("analyzer", "camera"),
        ),
        Layer(
            "src/panel",
            modules = listOf("request_guard", "views", "web_panel"),
            headers = listOf("web_files"),
        ),
        Layer(
            "src/station",
            modules = listOf("station"),
        ),
        Layer(
            "src/ui",
            modules = listOf("access_screen", "app", "events_screen", "gui", "settings_screen", "watch_screen", "words"),
            headers = listOf("canvas", "geometry", "owner_lock", "phone", "screen", "theme"),
        ),
        Layer(
            "src/platform",
            modules = listOf("android_camera", "sdl_canvas", "sdl_window", "shape_cache", "text_renderer", "video_encoder"),
            headers = listOf("device", "sdl_handles"),
            sources = listOf("android_device", "desktop"),
        ),
        // For the ESP32, with the Arduino IDE. The phone compiles what is in shared/ too.
        Layer(
            "firmware/vigil_esp32/src/shared/vision",
            modules = listOf(
                "appearance", "background", "blobs", "grid", "motion_detector", "person_classifier",
                "person_weights", "tracker", "watcher",
            ),
            headers = listOf("detection", "image", "names", "settings"),
        ),
        Layer(
            "firmware/vigil_esp32/src/shared/link",
            modules = listOf("channel", "device_session", "messages", "pairing", "tls_client"),
            headers = listOf("bytes"),
        ),
        Layer(
            "firmware/vigil_esp32/src/device",
            modules = listOf("alarm_board", "analyst", "console", "network", "status_light", "storage"),
        ),
    )

    private val tests = listOf("guard", "layering", "link", "media", "net", "panel", "security", "storage", "vision")
    private val scripts = listOf("analysis", "api", "app", "dom", "format", "live", "recordings", "security", "settings")

    val all: List<String> = listOf("README.md", "src/main.cpp", "cmake/embed_web.cmake") +
        listOf("ARCHITECTURE", "DETECTION", "PROTOCOL", "SECURITY").map { "docs/$it.md" } +
        listOf("firmware/vigil_alarm/vigil_alarm.ino", "firmware/vigil_esp32/vigil_esp32.ino", "firmware/vigil_esp32/config.h") +
        layers.flatMap { it.files } +
        listOf("app.css", "icon.svg", "index.html").map { "web/$it" } + scripts.map { "web/js/$it.js" } +
        listOf("check.h", "main.cpp", "support.h").map { "tests/$it" } + tests.map { "tests/${it}_test.cpp" }
}
