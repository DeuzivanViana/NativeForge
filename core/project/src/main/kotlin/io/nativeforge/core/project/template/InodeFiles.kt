package io.nativeforge.core.project.template

/** Files of the Inode example (`sdl3-inode`). Its folders are its architecture, so the project keeps them. */
internal object InodeFiles {

    /** A folder of `src/`: [headers] are .h files alone, [sources] .cpp files alone, [modules] pairs of both. */
    private class Layer(val name: String, val modules: List<String>, val headers: List<String> = emptyList(), val sources: List<String> = emptyList()) {
        val files: List<String>
            get() = (headers + modules).map { "src/$name/$it.h" } + (modules + sources).map { "src/$name/$it.cpp" }
    }

    private val layers = listOf(
        Layer(
            "base",
            modules = listOf("format", "job", "progress", "status", "utf8"),
        ),
        Layer(
            "codec",
            modules = listOf("bit_reader", "crc32", "deflate", "digest", "gzip", "inflate", "stream"),
        ),
        Layer(
            "files",
            modules = listOf(
                "batch_rename", "checksum", "file", "kind", "listing", "natural_order", "operations", "path",
                "recycle_bin", "search",
            ),
        ),
        Layer(
            "archive",
            modules = listOf("archive", "formats", "zip_writer"),
            headers = listOf("zip_layout"),
            sources = listOf("gzip_reader", "tar_reader", "zip_reader"),
        ),
        Layer(
            "browser",
            modules = listOf(
                "apps_place", "archive_place", "bin_place", "browser", "file_rows", "folder_place", "pane",
                "place", "row_order", "search_place", "settings",
            ),
            headers = listOf("phone", "row"),
        ),
        Layer(
            "ui",
            modules = listOf(
                "app", "brand", "browser_screen", "dialog", "drawer", "features", "form_dialog", "job_sheet",
                "menu_sheet", "opening", "painter", "pane_view", "pointer", "recycling", "thumbnails", "toast",
                "touch_map", "workbench",
            ),
            headers = listOf("canvas", "geometry", "icon", "input", "layer", "theme"),
        ),
        Layer(
            "viewers",
            modules = listOf("image_view", "text_buffer", "text_document", "text_layout", "viewer", "viewers"),
            sources = listOf("hex_viewer", "image_viewer", "text_editor", "text_viewer"),
        ),
        Layer(
            "actions",
            modules = listOf("catalog", "support"),
            headers = listOf("actions"),
            sources = listOf(
                "apps", "archiving", "handing_over", "inspection", "naming", "packages", "places", "removal",
                "searching", "transfer", "view_options",
            ),
        ),
        Layer(
            "platform",
            modules = listOf(
                "clipboard", "icon_art", "icon_cache", "pinch", "sdl_canvas", "sdl_pictures", "sdl_window", "settings_file",
                "shape_cache", "shortcuts", "text_renderer",
            ),
            headers = listOf("phone", "sdl_handles"),
            sources = listOf("android_phone", "desktop_phone"),
        ),
    )

    val all: List<String> = listOf("README.md", "docs/ARCHITECTURE.md", "src/main.cpp") +
        layers.flatMap { it.files } +
        listOf("check.h", "fake_canvas.h", "main.cpp", "temp_folder.h").map { "tests/$it" } +
        listOf("archive", "browser", "codec", "files", "layering", "ui", "viewers").map { "tests/${it}_test.cpp" }
}
