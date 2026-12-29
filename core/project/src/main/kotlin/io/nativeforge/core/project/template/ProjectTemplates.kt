package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.RuntimeKind

/**
 * Built-in templates. Order is the order shown in the "New project" screen: basic templates first, then the
 * examples from the most to the least complex.
 */
object ProjectTemplates {

    private val C_AND_CPP = listOf(Language.C, Language.CPP)
    private val CPP_AND_C = listOf(Language.CPP, Language.C)

    /** libandroid (sensors, looper, configuration) and liblog (the Android log) of the NDK. */
    private val ANDROID_LIBRARIES = listOf("-landroid", "-llog")

    /** Slint projects build with NativeForge itself (it runs slint-compiler) or with Slint's CMake functions. */
    private val SLINT_BUILD_SYSTEMS = listOf(BuildSystemKind.SINGLE, BuildSystemKind.CMAKE)

    /** Files of the Nightfile example. Its folders are its architecture, so the project keeps them. */
    private val CHESS_FILES: List<String> = listOf("README.md", "docs/ARCHITECTURE.md", "src/main.cpp") +
        filesIn(
            "src/chess",
            headers = listOf("board", "castling_rights", "move", "piece", "square"),
            modules = listOf(
                "attacks", "fen", "game_record", "move_generator", "notation", "outcome", "piece_letters", "position",
                "reach", "zobrist",
            ),
        ) +
        filesIn(
            "src/game",
            headers = listOf(
                "auto_save", "chess_clock", "game_observer", "game_settings", "hint_finder", "level", "move_advisor",
                "paced_advisor",
            ),
            modules = listOf("game_session", "material", "saved_game"),
        ) +
        filesIn(
            "src/engine",
            headers = listOf("evaluation_term", "score", "transposition_table"),
            modules = listOf(
                "difficulty", "engine_advisor", "evaluation_terms", "evaluator", "move_chooser", "move_ordering",
                "piece_placement", "position_summary", "search",
            ),
        ) +
        filesIn(
            "src/ui",
            headers = listOf(
                "board_geometry", "canvas", "geometry", "menu_choices", "navigator", "piece_slide", "pointer_event",
                "screen", "scroll_area", "services", "sound", "sound_effects", "theme",
            ),
            modules = listOf(
                "app", "board_input", "board_painter", "board_panel", "button", "choice_row", "dialog", "game_layout",
                "game_screen", "level_card", "menu_screen", "move_strip", "outcome_text", "player_panel",
                "promotion_picker",
            ),
        ) +
        filesIn(
            "src/platform",
            headers = listOf("sdl_handles"),
            modules = listOf(
                "file_game_store", "picture_cache", "sdl_canvas", "sdl_window", "shape_cache", "synth_sound_player",
                "text_renderer", "vector_art",
            ),
        ) +
        listOf("check.h", "fake_advisor.h", "recording_canvas.h", "main.cpp").map { "tests/$it" } +
        listOf("engine", "game", "layering", "move_generator", "rules", "ui").map { "tests/${it}_test.cpp" }

    /** [headers] are .h files alone; [modules] are pairs of a .h and a .cpp file. */
    private fun filesIn(folder: String, headers: List<String>, modules: List<String>): List<String> =
        (headers + modules).map { "$folder/$it.h" } + modules.map { "$folder/$it.cpp" }

    val all: List<ProjectTemplate> = listOf(
        SimpleTemplate(
            id = "console",
            displayName = "Console app",
            description = "Reads and writes text in the terminal.",
            details = "A program with main() that runs in the built-in terminal, with keyboard input. " +
                "Good for learning, algorithms and command line tools.",
            category = TemplateCategory.CONSOLE,
            runtime = RuntimeKind.CONSOLE,
            languages = CPP_AND_C,
            sources = { language ->
                if (language == Language.C) mapOf("src/main.c" to TemplateSources.CONSOLE_C)
                else mapOf("src/main.cpp" to TemplateSources.CONSOLE_CPP)
            },
        ),
        SimpleTemplate(
            id = "ncurses-tui",
            displayName = "Text UI (ncurses)",
            description = "Full screen terminal app with windows, colors, keys and taps.",
            details = "A menu and a panel drawn with ncurses: arrow keys, Enter and taps on the menu, colors, " +
                "a clock that ticks while waiting for keys, and a layout that follows screen rotation. " +
                "The bundled ncurses also has panels, menus and forms.",
            category = TemplateCategory.CONSOLE,
            runtime = RuntimeKind.CONSOLE,
            languages = C_AND_CPP,
            packages = listOf("ncursesw"),
            sources = { language -> resourceSources(language, "ncurses-tui") },
        ),
        SimpleTemplate(
            id = "multi-file",
            displayName = "Multi-file program",
            description = "Code split into modules with headers in include/.",
            details = "A grade book split into a module (header in include/, code in src/) and a main file that reads " +
                "names and grades and prints a report. Shows declarations vs. definitions, static helpers and " +
                "dynamic arrays in C, classes and the standard library in C++. Every file in src/ is built.",
            category = TemplateCategory.CONSOLE,
            runtime = RuntimeKind.CONSOLE,
            languages = C_AND_CPP,
            sources = { language ->
                if (language == Language.C) {
                    mapOf(
                        "src/main.c" to TemplateResources.read("multi-file/main.c"),
                        "src/grades.c" to TemplateResources.read("multi-file/grades.c"),
                        "include/grades.h" to TemplateResources.read("multi-file/grades.h"),
                    )
                } else {
                    mapOf(
                        "src/main.cpp" to TemplateResources.read("multi-file/main.cpp"),
                        "src/gradebook.cpp" to TemplateResources.read("multi-file/gradebook.cpp"),
                        "include/gradebook.hpp" to TemplateResources.read("multi-file/gradebook.hpp"),
                    )
                }
            },
        ),
        SimpleTemplate(
            id = "unit-tests",
            displayName = "Unit tests",
            description = "Functions with tests that run when you press Run.",
            details = "A small module and its unit tests with a tiny test helper (no library needed): each check " +
                "reports its file and line, the run lists PASS or FAIL per test, and the exit code counts the " +
                "failures. The C++ version registers tests with TEST(name), like GoogleTest.",
            category = TemplateCategory.CONSOLE,
            runtime = RuntimeKind.CONSOLE,
            languages = C_AND_CPP,
            sources = { language ->
                if (language == Language.C) {
                    mapOf(
                        "src/main.c" to TemplateResources.read("unit-tests/main.c"),
                        "src/textutil.c" to TemplateResources.read("unit-tests/textutil.c"),
                        "include/textutil.h" to TemplateResources.read("unit-tests/textutil.h"),
                        "include/check.h" to TemplateResources.read("unit-tests/check.h"),
                    )
                } else {
                    mapOf(
                        "src/main.cpp" to TemplateResources.read("unit-tests/main.cpp"),
                        "src/textutil.cpp" to TemplateResources.read("unit-tests/textutil.cpp"),
                        "include/textutil.hpp" to TemplateResources.read("unit-tests/textutil.hpp"),
                        "include/check.hpp" to TemplateResources.read("unit-tests/check.hpp"),
                    )
                }
            },
        ),
        SimpleTemplate(
            id = "cython-mandelbrot",
            displayName = "Cython (Meson)",
            description = "Python with C types, compiled to a C program.",
            details = "main.pyx draws an ASCII Mandelbrot set with a typed cdef function, times it against the " +
                "same code in plain Python and calls a C function from stats.c. Meson builds it with Cython; " +
                "NativeForge installs Python, Meson and Cython on the first build. Runs in the terminal; " +
                "it exports to the web with Python inside the page, but not as an app (which would need Python's library).",
            category = TemplateCategory.CONSOLE,
            runtime = RuntimeKind.CONSOLE,
            languages = listOf(Language.C),
            buildSystems = listOf(BuildSystemKind.MESON),
            packages = listOf("cython"),
            sources = {
                mapOf(
                    "src/main.pyx" to TemplateResources.read("cython-mandelbrot/main.pyx"),
                    "src/stats.c" to TemplateResources.read("cython-mandelbrot/stats.c"),
                    "src/stats.h" to TemplateResources.read("cython-mandelbrot/stats.h"),
                )
            },
            mesonBuild = { TemplateResources.read("cython-mandelbrot/meson.build") },
        ),
        SimpleTemplate(
            id = "raylib",
            displayName = "raylib game",
            description = "Game loop with text, shapes and touch input.",
            details = "raylib 6.2 drawing with OpenGL ES 2, full screen. Uses main() as on the desktop; " +
                "touch counts as mouse input. Files you open are read from the project folder.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = CPP_AND_C,
            packages = listOf("raylib"),
            sources = { language ->
                if (language == Language.C) mapOf("src/main.c" to TemplateResources.read("raylib/main.c"))
                else mapOf("src/main.cpp" to TemplateResources.read("raylib/main.cpp"))
            },
        ),
        SimpleTemplate(
            id = "sdl3",
            displayName = "SDL3 app",
            description = "Window, renderer and events with SDL 3.",
            details = "SDL 3.4 with the 2D renderer, full screen. Handles touch, keyboard, gamepads and audio. " +
                "Runs in SDL's own Android activity.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.SDL3,
            languages = CPP_AND_C,
            packages = listOf("sdl3"),
            sources = { language ->
                if (language == Language.C) mapOf("src/main.c" to TemplateSources.SDL3_C)
                else mapOf("src/main.cpp" to TemplateSources.SDL3)
            },
        ),
        SimpleTemplate(
            id = "sdl2",
            displayName = "SDL2 app",
            description = "Window, renderer and touch with SDL 2.",
            details = "SDL 2.32 with the 2D renderer, full screen, for code and tutorials written for SDL2. " +
                "#include <SDL.h> works as with sdl2-config. SDL2_image, SDL2_ttf and SDL2_mixer are in More › Libraries.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.SDL2,
            languages = CPP_AND_C,
            packages = listOf("sdl2"),
            sources = { language ->
                if (language == Language.C) mapOf("src/main.c" to TemplateSources.SDL2_C)
                else mapOf("src/main.cpp" to TemplateSources.SDL2_CPP)
            },
        ),
        SimpleTemplate(
            id = "imgui",
            displayName = "Dear ImGui",
            description = "Immediate-mode GUI on SDL3 + OpenGL ES 3.",
            details = "Dear ImGui 1.92 with its SDL3 and OpenGL ES 3 backends: windows, sliders, buttons and the " +
                "full demo window, scaled for phone screens. Good for tools, debug overlays and editors.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            packages = listOf("sdl3", "imgui", "opengles"),
            sources = { mapOf("src/main.cpp" to TemplateSources.IMGUI) },
        ),
        SimpleTemplate(
            id = "lvgl",
            displayName = "LVGL app",
            description = "Touch app with buttons, lists, sliders and a keyboard.",
            details = "LVGL 9.6 draws real app screens: buttons, switches, sliders, lists, tabs, charts, " +
                "message boxes and an on-screen keyboard, with themes and animations. Runs in the SDL2 host; " +
                "lv_nativeforge.h sets up the full screen display and touch. Sizes are in dp, like Android layouts.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.SDL2,
            languages = C_AND_CPP,
            packages = listOf("sdl2", "lvgl"),
            sources = { language ->
                if (language == Language.C) mapOf("src/main.c" to TemplateResources.read("lvgl/main.c"))
                else mapOf("src/main.cpp" to TemplateResources.read("lvgl/main.cpp"))
            },
        ),
        SimpleTemplate(
            id = "slint",
            displayName = "Slint app",
            description = "Declarative UI in a .slint file, logic in C++.",
            details = "Slint describes the screen in its own small language (app.slint): text, a text field, " +
                "buttons, a slider and a switch from its Material widgets, with properties and callbacks that " +
                "main.cpp reads and implements. NativeForge runs the Slint compiler on the phone to turn " +
                "app.slint into app.h. Runs in the SDL host; slint_nativeforge.h sets up the screen, touch " +
                "and the keyboard. Sizes are in dp.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            buildSystems = SLINT_BUILD_SYSTEMS,
            packages = listOf("sdl3", "slint"),
            minimumStandard = "c++20",
            cmakeLists = { slintCmake("src/main.cpp", "src/app.slint") },
            sources = {
                mapOf(
                    "src/main.cpp" to TemplateResources.read("slint/main.cpp"),
                    "src/app.slint" to TemplateResources.read("slint/app.slint"),
                )
            },
        ),
        SimpleTemplate(
            id = "sfml",
            displayName = "SFML app",
            description = "Graphics, window and audio with SFML 3.",
            details = "SFML 3.0 (C++17 or newer) rendering with OpenGL ES. sf::RenderWindow opens full screen; " +
                "touch events arrive as sf::Event::TouchBegan and friends.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("sfml"),
            sources = { mapOf("src/main.cpp" to TemplateSources.SFML) },
        ),
        SimpleTemplate(
            id = "allegro",
            displayName = "Allegro game",
            description = "Bouncing balls with Allegro 5: timer, events, shapes and text.",
            details = "Allegro 5.2 with its classic game loop: a 60 Hz timer, an event queue for taps, clicks and " +
                "keys, the primitives add-on for shapes and the TTF add-on for text. Tap to add a ball. The image, " +
                "audio, acodec and color add-ons are included too. Runs in the SDL2 host; main(int argc, char **argv) " +
                "works as on the desktop.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.SDL2,
            languages = C_AND_CPP,
            packages = listOf("sdl2", "allegro"),
            sources = { language -> resourceSources(language, "allegro") },
        ),
        SimpleTemplate(
            id = "opengles",
            displayName = "OpenGL ES 3",
            description = "Raw EGL and OpenGL ES with native_app_glue.",
            details = "No engine: android_main() from android_native_app_glue creates an EGL context and " +
                "draws with OpenGL ES 3. Best for learning graphics APIs.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = C_AND_CPP,
            packages = listOf("native-app-glue", "opengles"),
            sources = { language ->
                if (language == Language.C) mapOf("src/main.c" to TemplateSources.OPENGL_ES)
                else mapOf("src/main.cpp" to TemplateSources.OPENGL_ES_CPP)
            },
        ),
        SimpleTemplate(
            id = "vulkan",
            displayName = "Vulkan",
            description = "A spinning triangle with raw Vulkan.",
            details = "No engine: android_main() creates a Vulkan instance, swapchain and pipeline and draws a " +
                "triangle. The shaders are in shaders/ with their SPIR-V embedded in the source. Needs a device with Vulkan.",
            category = TemplateCategory.GRAPHICS,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = C_AND_CPP,
            packages = listOf("native-app-glue", "vulkan"),
            sources = { language ->
                mapOf(
                    if (language == Language.C) "src/main.c" to TemplateSources.VULKAN
                    else "src/main.cpp" to TemplateSources.VULKAN_CPP,
                    "shaders/triangle.vert" to TemplateSources.VULKAN_VERTEX_SHADER,
                    "shaders/triangle.frag" to TemplateSources.VULKAN_FRAGMENT_SHADER,
                )
            },
        ),
        SimpleTemplate(
            id = "sdl3-inode",
            displayName = "Expert file manager (Inode)",
            description = "SDL3: two panes, archives, search, recycle bin, installed apps, a text editor and viewers, in clean layers.",
            details = "A file manager for people who know their way around a file system, in black with an amber accent and " +
                "rounded shapes. Two panes, as tabs or side by side, with multi-select, copy and move between them, back and " +
                "forward, bookmarks and a side panel with every storage volume. Search by name, pattern or text, a recycle " +
                "bin, checksums, properties and hidden files. Opens zip, APK, JAR, tar, tar.gz and gz archives like folders, " +
                "extracts them safely and makes ZIP files, with its own DEFLATE code (no zlib). Shows what an APK is and " +
                "installs it, lists the installed apps, saves their APKs and uninstalls them. Renames many files at once with " +
                "a preview. Thumbnails, viewers for pictures (pinch to zoom, swipe), text and hex, and a text editor with " +
                "undo; Open with and Share. Long jobs run on a worker thread with progress and Cancel. Built to grow: files, " +
                "archives, screens, actions and Android are separate layers behind small interfaces, unit tests drive the " +
                "screens without a window (Run tests with " +
                "CMake), and docs/ARCHITECTURE.md shows how to add an action, a viewer or an archive format. Exported apps " +
                "ask for All files access on Android 11 and newer.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            // CMake first: it also builds the tests. Make and Meson have no use for the layers.
            buildSystems = listOf(BuildSystemKind.CMAKE, BuildSystemKind.SINGLE),
            packages = listOf("sdl3", "sdl3-image", "sdl3-ttf", "android-bridge"),
            minimumStandard = "c++20",
            exportPermissions = AppPermission.STORAGE.androidNames + AppPermission.ALL_FILES.androidNames +
                AppPermission.INSTALL_PACKAGES.androidNames + AppPermission.INSTALLED_APPS.androidNames,
            cmakeLists = { TemplateResources.read("sdl3-inode/CMakeLists.txt") },
            sources = { InodeFiles.all.associateWith { TemplateResources.read("sdl3-inode/$it") } },
        ),
        SimpleTemplate(
            id = "voxel-sandbox",
            displayName = "Voxel sandbox",
            description = "raylib + Box3D: an endless block world to build in and throw things around.",
            details = "A first-person block world without end, made from noise as you walk: seas, beaches, " +
                "forests and snowy peaks. Walk, run, jump, sneak, swim and fly with block-game movement; break " +
                "blocks, place them, or punch things with your bare hand. A creative inventory holds every block " +
                "and ten physical things (balls, crates, barrels, dominoes, tyres, bombs that blow craters...) " +
                "that Box3D makes roll, float and topple. Split into a few files; keyboard and mouse work too.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib", "box3d"),
            sources = {
                mapOf(
                    "src/main.cpp" to TemplateResources.read("voxel-sandbox/main.cpp"),
                    "src/game.hpp" to TemplateResources.read("voxel-sandbox/game.hpp"),
                    "src/world.cpp" to TemplateResources.read("voxel-sandbox/world.cpp"),
                    "src/player.cpp" to TemplateResources.read("voxel-sandbox/player.cpp"),
                    "src/things.cpp" to TemplateResources.read("voxel-sandbox/things.cpp"),
                    "src/ui.cpp" to TemplateResources.read("voxel-sandbox/ui.cpp"),
                )
            },
        ),
        SimpleTemplate(
            id = "sdl3-kortavo",
            displayName = "Video editor (Kortavo)",
            description = "SDL3 + OpenGL ES + MediaCodec: a video editor with layers, effects, captions and MP4 export.",
            details = "Edits videos on a timeline: cut, trim, reorder, layers of videos, photos, texts, vector shapes and " +
                "music, in any format from 9:16 to 21:9, with 30 transitions, 14 filters, color adjustments and 70 effects that lie one over the other, " +
                "each with settings and a stretch of its own. The outline of any text or shape can be formed point by point. " +
                "Every number can move through keyframes with curves, shapes draw themselves and repeat, and texts arrive " +
                "whole, by words or by letters. Clips have speed with the pitch of the voice kept, reverse, a " +
                "stabilizer, crop, masks, green screen and blend modes; sound has volume, leveling, " +
                "fades, beats that clips snap to and voice-over. A tap on the playhead marks a moment, and scopes show light " +
                "and colors. Captions are written from what is said, in 30 languages and " +
                "with an English translation, by whisper.cpp on the phone itself (it downloads its model once), or come from " +
                "SRT and WebVTT files; several languages can be seen at once, and words light up as they are said. The preview uses light copies of large videos, the export always the originals. Exports up to 4K in H.264 or H.265 with the phone's " +
                "own encoder, and projects save themselves, with undo. The project is made to grow: fourteen layers behind " +
                "small interfaces, tests that drive the screens without a window (Run tests), and docs/ that say where each " +
                "new thing goes.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            // Each folder is a library of its own.
            buildSystems = listOf(BuildSystemKind.CMAKE),
            packages = listOf("sdl3", "sdl3-image", "sdl3-ttf", "nlohmann-json", "opengles", "android-bridge", "whisper"),
            minimumStandard = "c++20",
            exportPermissions = AppPermission.MICROPHONE.androidNames + AppPermission.STORAGE.androidNames +
                AppPermission.VIBRATE.androidNames + AppPermission.INTERNET.androidNames,
            cmakeLists = { TemplateResources.read("sdl3-kortavo/CMakeLists.txt") },
            sources = { KortavoFiles.all.associateWith { TemplateResources.read("sdl3-kortavo/$it") } },
        ),
        SimpleTemplate(
            id = "sdl3-vigil",
            displayName = "Security camera (Vigil)",
            description = "SDL3 + Mbed TLS: records people, movement and new lights, with a web panel and an optional ESP32.",
            details = "Turns a phone into a security camera. It learns how the scene looks when it is empty, tells people, " +
                "moving things, new lights and a covered lens apart, and records only then: H.264 video from four seconds " +
                "before the event, with a journal of what happened. The phone serves a web panel to the browsers on your " +
                "Wi-Fi with the live picture, what the detector sees, recordings, charts and settings. It works alone; an " +
                "ESP32 can connect and take over the analysis with the same detector (its firmware for the Arduino IDE is in " +
                "firmware/), and an Arduino can add a heat sensor and a buzzer. Security comes first: TLS 1.3 with pinned " +
                "certificates, one-time login codes, a strict web page, recordings encrypted under a key in the Android " +
                "Keystore, and the phone's screen lock in front of codes and settings. Clean layers behind small interfaces, " +
                "with tests that run both ends of the protocol (Run tests); docs/ explains architecture, detection, " +
                "protocol and security, and how to give the ESP32 its own camera.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            // The page of the web panel becomes part of the program in a CMake step.
            buildSystems = listOf(BuildSystemKind.CMAKE),
            packages = listOf("sdl3", "sdl3-ttf", "stb", "mbedtls", "android-bridge"),
            minimumStandard = "c++20",
            exportPermissions = AppPermission.CAMERA.androidNames + AppPermission.INTERNET.androidNames +
                AppPermission.BIOMETRIC.androidNames,
            cmakeLists = { TemplateResources.read("sdl3-vigil/CMakeLists.txt") },
            sources = { VigilFiles.all.associateWith { TemplateResources.read("sdl3-vigil/$it") } },
        ),
        SimpleTemplate(
            id = "sdl3-chess",
            displayName = "Chess against the CPU (Nightfile)",
            description = "SDL3: a full chess game with eight levels, in a project organised by SOLID and Clean Code.",
            details = "Chess with a slim dark look. Tap or drag the pieces, with dots on the legal squares, slides and " +
                "sounds; premove while the CPU thinks, take moves back, ask for a hint, flip the board and look back at " +
                "any move. Eight levels, from one that leaves pieces hanging to a full alpha-beta search on its own " +
                "thread, and clocks from 1 to 15 minutes with increments. Every rule is there: castling, en passant, " +
                "the choice of promotion, repetition, fifty moves and too little material. An unfinished game is " +
                "saved. Pieces and icons are SVG text and the sounds are synthesized, so there are no files to load. " +
                "The project is also a study of clean architecture: the rules, the game, the CPU, the screens and SDL are " +
                "separate layers behind small interfaces, unit tests play whole games without a window (Run tests with " +
                "CMake), and docs/ARCHITECTURE.md shows where to change what and whether the effort pays off.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            // CMake first: it also builds the tests. Make and Meson have no use for the layers.
            buildSystems = listOf(BuildSystemKind.CMAKE, BuildSystemKind.SINGLE),
            packages = listOf("sdl3", "sdl3-image", "sdl3-ttf"),
            minimumStandard = "c++20",
            cmakeLists = { TemplateResources.read("sdl3-chess/CMakeLists.txt") },
            sources = { CHESS_FILES.associateWith { TemplateResources.read("sdl3-chess/$it") } },
        ),
        SimpleTemplate(
            id = "raylib-netscan",
            displayName = "Network scanner (NetSpecter)",
            description = "raylib + JNI: find and identify every device on your Wi-Fi, port scan, speed test, hacker style.",
            details = "A LAN recon tool with a CRT terminal look (a fragment shader adds scanlines, glow, colour " +
                "fringes and glitches), a radar, digital rain and synthesized sound effects. SCAN finds the devices on " +
                "the network with a ping sweep, TCP probes, NetBIOS, mDNS, SSDP/UPnP, the ARP table and reverse DNS, " +
                "then guesses each one's type, model and OS (router, iPhone, Chromecast, printer, NAS...) from MAC " +
                "vendors, service records, open ports and TTLs, and shows why. NET has the Wi-Fi signal, band and " +
                "channel, subnet maths, gateway latency, DNS and the public IP. SPEED measures latency, jitter, " +
                "download, upload and bufferbloat against Cloudflare. PORTS scans TCP ports with banners; NERD and " +
                "LOG show traffic counters, scan telemetry and every probe. Split into ten C++ files. Exported apps " +
                "get the Internet and Wi-Fi state permissions. Only scan networks you own.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib"),
            linkerFlags = ANDROID_LIBRARIES,
            exportPermissions = AppPermission.INTERNET.androidNames + "android.permission.ACCESS_WIFI_STATE",
            sources = {
                mapOf(
                    "include/netspecter.h" to TemplateResources.read("raylib-netscan/netspecter.h"),
                    "include/ui.h" to TemplateResources.read("raylib-netscan/ui.h"),
                    "src/main.cpp" to TemplateResources.read("raylib-netscan/main.cpp"),
                    "src/ui.cpp" to TemplateResources.read("raylib-netscan/ui.cpp"),
                    "src/sound.cpp" to TemplateResources.read("raylib-netscan/sound.cpp"),
                    "src/net.cpp" to TemplateResources.read("raylib-netscan/net.cpp"),
                    "src/discovery.cpp" to TemplateResources.read("raylib-netscan/discovery.cpp"),
                    "src/fingerprint.cpp" to TemplateResources.read("raylib-netscan/fingerprint.cpp"),
                    "src/ports.cpp" to TemplateResources.read("raylib-netscan/ports.cpp"),
                    "src/speedtest.cpp" to TemplateResources.read("raylib-netscan/speedtest.cpp"),
                    "src/platform.cpp" to TemplateResources.read("raylib-netscan/platform.cpp"),
                    "src/oui.cpp" to TemplateResources.read("raylib-netscan/oui.cpp"),
                )
            },
        ),
        SimpleTemplate(
            id = "sdl3-tagshell",
            displayName = "NFC toolkit (TagShell)",
            description = "SDL3 + JNI: read, write, edit, copy, lock and password-protect NFC tags, read bank cards (EMV), hacker style.",
            details = "A full NFC tool with a green terminal look, animations and synthesized sound effects. READ shows " +
                "the tag type, technologies, serial number, ATQA/SAK, the NXP originality signature (checked with " +
                "ECDSA), password protection, memory, NDEF size and every record (open, details with hex, copy). " +
                "WRITE builds records: text, URL, phone, e-mail, SMS, location, Wi-Fi, contact, app, custom MIME, " +
                "Bluetooth and small images (drawn in a pixel editor or imported from a picture and dithered into a " +
                "tiny PNG); batch mode writes many tags. MEM is the colour-coded memory map, where user pages can be " +
                "edited. TASKS: copy, erase, format, lock read-only, set or remove a password (NTAG21x, Ultralight " +
                "EV1), unlock and read, and raw commands in hex; irreversible actions need a button held for 3 s. " +
                "LOG traces every command. A virtual NTAG215 lets phones without NFC try everything. Split into " +
                "several files: UI, drawing, sound, NDEF, PNG, tags, signature. Exported apps get the NFC permission.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.C),
            packages = listOf("sdl3", "stb"),
            exportPermissions = AppPermission.NFC.androidNames,
            sources = {
                listOf("main", "gfx", "sound", "ndef", "image", "tag", "ecc", "emv").associate { "src/$it.c" to TemplateResources.read("sdl3-tagshell/$it.c") } +
                    ("include/tagshell.h" to TemplateResources.read("sdl3-tagshell/tagshell.h"))
            },
        ),
        SimpleTemplate(
            id = "raylib-bluetooth",
            displayName = "Bluetooth scanner (Halo)",
            description = "raylib + JNI: nearby BLE and Classic devices with decoded advertisements, radar and GATT, modern look.",
            details = "A Bluetooth inspector for people who know the protocol, in graphite and electric blue. DEVICES lists " +
                "every BLE and Classic device in range with smoothed RSSI, a trend line, estimated distance, address type " +
                "(public, random static, resolvable or non-resolvable private), vendor and what the advertisement says it " +
                "is; filters for beacons and trackers. RADAR places them by distance. A device's page has the RSSI chart " +
                "with min, max, mean and deviation, the observed advertising interval, PHYs, legacy or extended PDUs, TX " +
                "power, the advertisement field by field (flags, named service UUIDs, appearance, Class of Device), decoded " +
                "payloads (iBeacon, AltBeacon, Eddystone UID/URL/TLM/EID, Apple Continuity and Find My, Microsoft Swift " +
                "Pair and CDP, Google Fast Pair and Find Hub, Ruuvi, BTHome, ATC thermometers, Tile and SmartTag) and the " +
                "raw AD structures in hex. GATT connects on request, lists services and characteristics and reads the " +
                "public values, without writing. ADAPTER shows what the phone's controller supports (2M and Coded PHY, " +
                "extended advertising, LE Audio) and live statistics, and copies a CSV. DEMO simulates devices. Split into " +
                "eleven C++ files. Exported apps get the Bluetooth and Location permissions.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib"),
            linkerFlags = ANDROID_LIBRARIES,
            exportPermissions = AppPermission.BLUETOOTH.androidNames + AppPermission.LOCATION.androidNames,
            // Listed one by one: .github/scripts/compile-examples.py finds the files by these literals.
            sources = {
                mapOf(
                    "include/halo.h" to TemplateResources.read("raylib-bluetooth/halo.h"),
                    "include/ui.h" to TemplateResources.read("raylib-bluetooth/ui.h"),
                    "include/app.h" to TemplateResources.read("raylib-bluetooth/app.h"),
                    "src/main.cpp" to TemplateResources.read("raylib-bluetooth/main.cpp"),
                    "src/screens.cpp" to TemplateResources.read("raylib-bluetooth/screens.cpp"),
                    "src/detail.cpp" to TemplateResources.read("raylib-bluetooth/detail.cpp"),
                    "src/ui.cpp" to TemplateResources.read("raylib-bluetooth/ui.cpp"),
                    "src/adv.cpp" to TemplateResources.read("raylib-bluetooth/adv.cpp"),
                    "src/names.cpp" to TemplateResources.read("raylib-bluetooth/names.cpp"),
                    "src/oui.cpp" to TemplateResources.read("raylib-bluetooth/oui.cpp"),
                    "src/devices.cpp" to TemplateResources.read("raylib-bluetooth/devices.cpp"),
                    "src/gatt.cpp" to TemplateResources.read("raylib-bluetooth/gatt.cpp"),
                    "src/platform.cpp" to TemplateResources.read("raylib-bluetooth/platform.cpp"),
                    "src/demo.cpp" to TemplateResources.read("raylib-bluetooth/demo.cpp"),
                )
            },
        ),
        SimpleTemplate(
            id = "cython-quanta",
            displayName = "Exact calculator in Cython (Quanta)",
            description = "C + Cython: exact fractions and big integers, factoring, primes, integrals, Braille plots.",
            details = "A calculator and number lab for the terminal, in ice blue on black, whose engine is Cython " +
                "compiled to C and linked into a C program with an embedded Python. Numbers stay exact: 0.1 is " +
                "1/10, 1/7 shows as 0.(142857), sqrt(8/18) is 2/3, and integers have no size limit. Define " +
                "variables and functions (f(x) = x^2 - 2), use 70 functions, and integrate, solve, differentiate " +
                "and sum series. :factor splits numbers with Miller-Rabin, Pollard-Brent and p-1 in typed C " +
                "without the GIL; :primes runs a segmented sieve; :plot draws up to three curves in Braille with " +
                "their roots; :bench times one loop as interpreted Python, untyped Cython and typed Cython. The " +
                "C side is a line editor with live colouring, Tab completion and history. The first build " +
                "downloads Python from the Termux repository, so it needs the internet once; Cython comes " +
                "with NativeForge. Runs in the IDE and exports to the web with Python inside the page; an exported app would not carry Python. Five .pyx modules and two C files.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.CONSOLE,
            languages = listOf(Language.C),
            buildSystems = listOf(BuildSystemKind.CMAKE),
            // The bundled Cython, as in the Meson example: pip on the phone cannot read the
            // certificate store it was built for, so installing Cython with it fails there.
            packages = listOf("cython"),
            downloadedPackages = listOf("python"),
            cmakeLists = { TemplateResources.read("cython-quanta/CMakeLists.txt") },
            sources = {
                listOf("host.h", "term.h", "mulmod.h").associate { "include/$it" to TemplateResources.read("cython-quanta/$it") } +
                    listOf("main.c", "term.c", "qnum.pyx", "qexpr.pyx", "qexpr.pxd", "qplot.pyx", "qbench.pyx", "quanta.pyx")
                        .associate { "src/$it" to TemplateResources.read("cython-quanta/$it") }
            },
        ),
        SimpleTemplate(
            id = "ncurses-bitsmith",
            displayName = "Crypto and encoding bench (Bitsmith)",
            description = "ncurses: hashes, HMAC, Base64/32, JWT, TOTP codes, UUIDs, passwords, dates and number bases.",
            details = "A terminal tool for developers in black with lime and violet, every algorithm written from its " +
                "standard. HASH: MD5, SHA-1, SHA-224/256/384/512, CRC-32, Adler-32 and the SRI string of text, hex " +
                "bytes or a whole file (@/path, hashed on a worker thread with progress), plus HMAC with a key. " +
                "CODEC: Base64, Base64url, Base32, hex, C array, URL encoding and code points, and decoding of " +
                "each. JWT: header and payload as indented JSON, claims as dates, expiry, and the HS256/384/512 " +
                "signature checked against a secret. TOTP: live 2FA codes from a Base32 secret or an otpauth:// " +
                "URI (SHA-1/256/512, 6 or 8 digits). GEN: passwords with their entropy, UUID v4 and v7, random " +
                "keys, and a strength check. TIME: Unix seconds/ms/ns, ISO 8601, RFC 2822, FILETIME. BASE: " +
                "every base, C integer types, byte order and IEEE 754 fields. TEST: 26 known-answer tests from the " +
                "RFCs and a speed test. Tap a row to copy it. Split into five C files.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.CONSOLE,
            languages = listOf(Language.C),
            packages = listOf("ncursesw"),
            sources = {
                listOf("bitsmith", "ui").associate { "include/$it.h" to TemplateResources.read("ncurses-bitsmith/$it.h") } +
                    listOf("main", "ui", "crypto", "codec", "tools").associate { "src/$it.c" to TemplateResources.read("ncurses-bitsmith/$it.c") }
            },
        ),
        SimpleTemplate(
            id = "sdl3-spacemap",
            displayName = "Disk space map (Spacemap)",
            description = "SDL3 + SDL_ttf: scan storage, see it as a treemap, find the largest files and duplicates, free space.",
            details = "A storage analyzer in C, drawn with SDL3's renderer and the phone's fonts. Pick the whole storage, " +
                "DCIM, Download or another folder and a worker thread measures it with lstat (symbolic links are " +
                "never followed and other file systems are not entered) while the screen counts files and bytes. " +
                "The map is a squarified treemap coloured by kind (images, video, audio, documents, archives, apps, " +
                "code, databases) with folders nested two levels deep: tap a tile to select it, tap again to open, " +
                "Back goes up, and breadcrumbs jump to any folder above. Panels list the contents with their share, " +
                "the 200 largest files, the space per kind, and duplicates (same size, same first 64 KiB, then byte " +
                "for byte) with the space they waste. Deleting needs the button held for two seconds. Landscape puts " +
                "the panel beside the map. Split into six C files. Exported apps ask for storage access.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.C),
            packages = listOf("sdl3", "sdl3-ttf"),
            exportPermissions = AppPermission.STORAGE.androidNames + AppPermission.ALL_FILES.androidNames,
            sources = {
                mapOf("include/spacemap.h" to TemplateResources.read("sdl3-spacemap/spacemap.h")) +
                    listOf("main", "ui", "scan", "treemap", "dupes", "platform").associate { "src/$it.c" to TemplateResources.read("sdl3-spacemap/$it.c") }
            },
        ),
        SimpleTemplate(
            id = "imgui-strata",
            displayName = "SQLite workbench (Strata)",
            description = "Dear ImGui + SQLite: open any .db, browse tables, schema, run SQL with query plans, CSV export.",
            details = "A database tool for developers in near-black with a teal accent, drawn with Dear ImGui on SDL3 and " +
                "OpenGL ES 3. Opens any SQLite file from the phone's storage (found by its header, not its name) " +
                "read-only, or makes a sample shop database to try it on. BROWSE pages through a table or view with " +
                "a WHERE filter and sorting by any column; tap a row for every value, blobs as a hex dump, and copy it " +
                "as JSON or an INSERT. SCHEMA lists tables, views, indexes and triggers with columns, keys, foreign " +
                "keys, STRICT and WITHOUT ROWID. SQL runs scripts on a worker thread (Stop interrupts them) with " +
                "timings, row counts, the error position, EXPLAIN QUERY PLAN as a tree, history and CSV export. " +
                "INFO shows page size, journal mode, versions and runs integrity and foreign key checks. Writing needs " +
                "an explicit \"Allow writes\" that reopens the file read-write. Touch scrolling with flings. Split " +
                "into six C++ files. Exported apps ask for storage access.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            packages = listOf("sdl3", "imgui", "opengles", "sqlite3"),
            minimumStandard = "c++20",
            exportPermissions = AppPermission.STORAGE.androidNames + AppPermission.ALL_FILES.androidNames,
            sources = {
                listOf("strata", "app").associate { "include/$it.h" to TemplateResources.read("imgui-strata/$it.h") } +
                    listOf("main", "ui", "views", "db", "sample", "platform").associate { "src/$it.cpp" to TemplateResources.read("imgui-strata/$it.cpp") }
            },
        ),
        SimpleTemplate(
            id = "lvgl-tracer",
            displayName = "Network diagnostics (Tracer)",
            description = "LVGL: DNS lookups, ping with a chart, traceroute, port scan, TLS certificates, HTTP headers, whois.",
            details = "A network toolbox in the style of dig, ping and traceroute, written in C with LVGL. DNS sends its " +
                "own queries (A, AAAA, MX, TXT, NS, SOA, CAA, SRV, PTR, DS and more) to a chosen resolver over UDP with " +
                "EDNS, falls back to TCP when the answer is truncated, and prints the sections like dig. Ping uses " +
                "unprivileged ICMP sockets and draws the round-trip times on a chart. Trace shows each router on the " +
                "way, with names. Ports checks TCP services in parallel. TLS shows the protocol, cipher and the whole " +
                "certificate chain with expiry dates; HTTP shows redirects, headers and missing security headers; " +
                "whois follows the registry referrals. The tools run on their own thread, the log can be copied, and " +
                "the settings are saved. Split into five C files.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL2,
            languages = listOf(Language.C),
            packages = listOf("sdl2", "lvgl"),
            exportPermissions = AppPermission.INTERNET.androidNames,
            sources = {
                mapOf("include/tracer.h" to TemplateResources.read("lvgl-tracer/tracer.h")) +
                    listOf("main", "ui", "dns", "probe", "java").associate { "src/$it.c" to TemplateResources.read("lvgl-tracer/$it.c") }
            },
        ),
        SimpleTemplate(
            id = "raylib-seismo",
            displayName = "Sensor lab (Seismo)",
            description = "raylib + NDK sensors: every sensor's specs, oscilloscope, FFT, jitter stats, CSV, level, compass.",
            details = "A measuring tool for the phone's sensors in an oscilloscope style, drawn with raylib. SENSORS " +
                "lists every sensor with its vendor, maximum rate, resolution, FIFO size and reporting mode. SCOPE " +
                "draws the chosen sensor's channels and their magnitude live (1 to 10 s, 5 Hz up to the sensor's " +
                "maximum), with hold and CSV recording to the app's folder, then sharing. FFT shows the spectrum " +
                "(Hann window, resampled to a uniform rate) and the peak frequency in Hz and rpm: put the phone on a " +
                "washing machine or a fan. STATS gives mean, standard deviation, min, max and RMS per channel, and the " +
                "real sampling rate, jitter and a histogram of intervals. LEVEL is a bubble level with zeroing and an " +
                "edge mode; COMPASS a tilt-compensated compass with field strength and dip. The sensors run on their " +
                "own thread with an ALooper and stop in the background. Split into five C++ files.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib"),
            linkerFlags = ANDROID_LIBRARIES,
            // Exported apps target Android 12+, where sensors above 200 Hz need this permission.
            exportPermissions = AppPermission.SENSORS.androidNames,
            sources = {
                // Literal paths: .github/scripts/compile-examples.py reads them to build NativeActivity examples.
                mapOf(
                    "include/seismo.h" to TemplateResources.read("raylib-seismo/seismo.h"),
                    "src/main.cpp" to TemplateResources.read("raylib-seismo/main.cpp"),
                    "src/sensors.cpp" to TemplateResources.read("raylib-seismo/sensors.cpp"),
                    "src/dsp.cpp" to TemplateResources.read("raylib-seismo/dsp.cpp"),
                    "src/ui.cpp" to TemplateResources.read("raylib-seismo/ui.cpp"),
                    "src/views.cpp" to TemplateResources.read("raylib-seismo/views.cpp"),
                )
            },
        ),
        SimpleTemplate(
            id = "sdl3-pixelcam",
            displayName = "Old phone camera (Pixelcam)",
            description = "SDL3 + NDK Camera2: live camera and photos with the bad quality of a 2002 to 2006 phone.",
            details = "Takes pictures like a phone from twenty years ago, live in the viewfinder. The frames come from " +
                "Android's Camera2 API in C (camera2ndk and AImageReader), and the filter repeats what the old hardware " +
                "did: a soft plastic lens with dark corners and color fringes, a tiny sensor that sees one color per " +
                "pixel, with noise that grows in the dark, wrong white balance, burnt skies, smeared detail, sharpening " +
                "halos, strong JPEG compression and a screen with 65,536 or 4,096 colors. Four phones: 3GP video (2003, " +
                "144x176), CIF (2002), VGA (2004) and 1.3 megapixels (2006), each a table of numbers in filter.c to " +
                "play with. Digital zoom, light, front camera, shutter sound, and an album to share photos, delete them " +
                "or copy them to the gallery. Without a camera it shows a test picture. Split into four C files. " +
                "Exported apps ask for the camera.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.C),
            packages = listOf("sdl3", "stb"),
            linkerFlags = listOf("-lcamera2ndk", "-lmediandk") + ANDROID_LIBRARIES,
            exportPermissions = AppPermission.CAMERA.androidNames,
            sources = {
                mapOf("include/pixelcam.h" to TemplateResources.read("sdl3-pixelcam/pixelcam.h")) +
                    listOf("main", "camera", "filter", "photos").associate { "src/$it.c" to TemplateResources.read("sdl3-pixelcam/$it.c") }
            },
        ),
        SimpleTemplate(
            id = "sdl3-fieldbook",
            displayName = "Field journal (Fieldbook)",
            description = "SDL3 + android-bridge: dictated notes with place and photos, read aloud, pinned, locked by fingerprint.",
            details = "Shows how a C++ program uses Android's own services without Java or JNI code, through the " +
                "android-bridge library (<nf/android.hpp>). Notes are dictated or typed in the system's dialogs and " +
                "stamped with the position, battery and time. A note can be read aloud, copied, shared, opened on a " +
                "map, pinned as a notification that brings it back, given a photo from the system's file picker, and " +
                "locked behind the fingerprint, face or screen lock (which hides it but does not encrypt it). The " +
                "journal is saved as a Markdown file anywhere the user wants. Follows the phone's dark theme, turns " +
                "on the torch and vibrates. Requests return at once and their answers arrive as events, read once " +
                "per frame in app.cpp. Split into five C++ files. Exported apps get the Location, Notifications, " +
                "Vibration and Fingerprint permissions.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            packages = listOf("sdl3", "sdl3-image", "sdl3-ttf", "android-bridge", "nlohmann-json"),
            minimumStandard = "c++20",
            exportPermissions = AppPermission.LOCATION.androidNames + AppPermission.NOTIFICATIONS.androidNames +
                AppPermission.VIBRATE.androidNames + AppPermission.BIOMETRIC.androidNames,
            sources = {
                listOf("app", "journal", "photo", "ui").associate { "include/$it.h" to TemplateResources.read("sdl3-fieldbook/$it.h") } +
                    listOf("main", "app", "journal", "photo", "ui").associate { "src/$it.cpp" to TemplateResources.read("sdl3-fieldbook/$it.cpp") }
            },
        ),
        SimpleTemplate(
            id = "sdl3-nfc",
            displayName = "NFC tag reader",
            description = "SDL3 + JNI: dump NFC tags and cards at the byte level, terminal style.",
            details = "Hold an NFC tag, card, sticker or phone to the back of the phone for a low-level dump in a " +
                "green-on-black terminal: UID size and chip maker, NFC-A ATQA/SAK bits with a chip guess, NFC-B " +
                "frame limits, FeliCa IDm/PMm, ISO-DEP historical bytes, and the NDEF message as a hex dump with " +
                "each record's header bits, TNF, type and decoded payload (text, URI prefix, smart poster, Wi-Fi, " +
                "Bluetooth, Android app). Then it talks to the tag with transceive() and shows the trace: " +
                "GET_VERSION, READ_SIG and a page dump on Ultralight/NTAG, a MIFARE Classic sector dump with the " +
                "public default keys and decoded access bits, ISO 15693 system info and blocks, and APDUs on smart " +
                "cards (DESFire GetVersion, SELECT PPSE as a BER-TLV tree, Type 4 CC file). Read-only: nothing is " +
                "written to the tag. Reading runs on its own thread; text size buttons and COPY to the clipboard. " +
                "Says so when the phone has no NFC or it is off, with a button to the NFC settings. Exported apps " +
                "get the NFC permission.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = C_AND_CPP,
            packages = listOf("sdl3"),
            exportPermissions = AppPermission.NFC.androidNames,
            sources = { language -> resourceSources(language, "sdl3-nfc") },
        ),
        SimpleTemplate(
            id = "slint-dashboard",
            displayName = "Phone dashboard (Slint)",
            description = "Live battery, CPU, RAM, storage and temperatures; black theme.",
            details = "A dark, monochrome dashboard written with Slint: a battery ring with temperature, voltage and " +
                "current, CPU usage with a one-minute graph and a bar per core, RAM, swap, storage, the thermal " +
                "status, the temperature sensors and the screen. The data comes from Android through JNI " +
                "(BatteryManager, PowerManager), NDK functions and Linux files, read on a background thread once " +
                "a second. The screen is described in dashboard.slint, compiled on the phone.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            buildSystems = SLINT_BUILD_SYSTEMS,
            packages = listOf("sdl3", "slint"),
            minimumStandard = "c++20",
            cmakeLists = { slintCmake("src/main.cpp src/device_stats.cpp", "src/dashboard.slint") },
            sources = {
                listOf("main.cpp", "device_stats.cpp", "device_stats.h", "dashboard.slint")
                    .associate { "src/$it" to TemplateResources.read("slint-dashboard/$it") }
            },
        ),
        SimpleTemplate(
            id = "sdl3-file-explorer",
            displayName = "Mini file explorer",
            description = "SDL3: browse the phone's folders, preview files, create and delete.",
            details = "A touch file manager for the phone's shared storage: shortcuts to Download, Documents, DCIM and " +
                "the app's private folder, folders first with sizes and dates, Back to return, hidden files on " +
                "demand, a preview of text files or a hex dump of others, New folder, and Delete with a " +
                "confirmation. Uses opendir(), stat() and fopen() in C, std::filesystem in C++. Exported apps on " +
                "Android 11 and newer open the All files access setting so they can see every file.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = C_AND_CPP,
            packages = listOf("sdl3"),
            exportPermissions = AppPermission.STORAGE.androidNames + AppPermission.ALL_FILES.androidNames,
            sources = { language -> resourceSources(language, "sdl3-file-explorer") },
        ),
        SimpleTemplate(
            id = "sdl3-documents",
            displayName = "Save text to Documents",
            description = "SDL3 + JNI: write .txt files to the phone's Documents folder.",
            details = "Type a note with the on-screen keyboard and save it as a new file or add it to a journal in " +
                "Documents/<project name>, outside the app's own storage: the Files app, a computer over USB and " +
                "other apps see it, and it stays when the app is uninstalled. Files are written with plain fopen() " +
                "(std::ofstream in C++); JNI only finds the Documents folder. Asks for the storage permission where " +
                "Android needs it (Android 10 and older, and inside NativeForge). Exported apps get the Shared " +
                "storage permission.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = C_AND_CPP,
            packages = listOf("sdl3"),
            exportPermissions = AppPermission.STORAGE.androidNames,
            sources = { language -> resourceSources(language, "sdl3-documents") },
        ),
        SimpleTemplate(
            id = "android-raylib",
            displayName = "Android APIs (raylib)",
            description = "raylib + NDK + JNI: sensors, battery, Intents.",
            details = "A raylib screen that talks to Android in both ways native code can: NDK C APIs for the " +
                "accelerometer and light sensor (tilt the phone to roll a ball), the language, dark mode and " +
                "density, and the log; and Java APIs through JNI for the device name (android.os.Build), the " +
                "battery level and temperature, and Intents that open a web page or share text with another app.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib"),
            linkerFlags = ANDROID_LIBRARIES,
            sources = { mapOf("src/main.cpp" to TemplateResources.read("android-raylib/main.cpp")) },
        ),
        SimpleTemplate(
            id = "sdl3-snake",
            displayName = "Snake game",
            description = "SDL3 2D renderer: swipe to steer, best score saved.",
            details = "A complete little game with SDL3's 2D renderer: swipe or use the arrow keys to steer, eat to " +
                "grow, and the game speeds up. The board and text are sized from the screen, so it fits every phone " +
                "upright or sideways. The best score is saved in the app's private folder. The same source builds " +
                "as C or C++.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = C_AND_CPP,
            packages = listOf("sdl3"),
            // Written in the common part of C and C++: the same file serves both languages.
            sources = { language ->
                mapOf((if (language == Language.C) "src/main.c" else "src/main.cpp") to TemplateResources.read("sdl3-snake/main.c"))
            },
        ),
        SimpleTemplate(
            id = "lvgl-tasks",
            displayName = "To-do list app",
            description = "LVGL: tabs, check boxes, keyboard, chart; saves its data.",
            details = "A complete small app with LVGL (C or C++): add tasks with the on-screen keyboard, tick them off, " +
                "delete them, and follow your progress on an arc and a bar chart. Tasks are saved in the app's " +
                "private folder and loaded at the next start.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL2,
            languages = C_AND_CPP,
            packages = listOf("sdl2", "lvgl"),
            sources = { language -> resourceSources(language, "lvgl-tasks") },
        ),
        SimpleTemplate(
            id = "android-console",
            displayName = "Android APIs (terminal)",
            description = "Device info, live sensors and the Android log, from C in the terminal.",
            details = "A terminal program that calls the Android NDK's C functions directly, with no Java: the device " +
                "model and Android version from system properties, CPU and memory, a list of the phone's sensors " +
                "and live accelerometer, gyroscope and light readings (ASensorManager), and lines written to " +
                "the Android log. Links -landroid and -llog. The same source builds as C or C++.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.CONSOLE,
            languages = C_AND_CPP,
            linkerFlags = ANDROID_LIBRARIES,
            // Written in the common part of C and C++: the same file serves both languages.
            sources = { language ->
                mapOf((if (language == Language.C) "src/main.c" else "src/main.cpp") to TemplateResources.read("android-console/main.c"))
            },
        ),
        SimpleTemplate(
            id = "sdl3-synth",
            displayName = "Touch synthesizer",
            description = "SDL3 audio: play notes with up to 10 fingers.",
            details = "Generates sound in real time with an SDL3 audio stream: each finger plays a note of a " +
                "pentatonic scale, brighter towards the top of the screen. Shows multi-touch, audio callbacks " +
                "and SDL's built-in debug text. No sound files needed.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = C_AND_CPP,
            packages = listOf("sdl3"),
            sources = { language -> resourceSources(language, "sdl3-synth") },
        ),
        SimpleTemplate(
            id = "raylib-3d-physics",
            displayName = "3D physics playground",
            description = "raylib 3D + Box3D physics + raygui.",
            details = "A 3D scene with a pyramid of boxes simulated by Box3D 0.1 (the 3D engine by the author of " +
                "Box2D) and drawn by raylib. Drag to orbit, pinch to zoom, tap the floor to drop a box or a ball " +
                "and press Shoot to fire one from the camera.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib", "raygui", "box3d"),
            sources = { mapOf("src/main.cpp" to TemplateResources.read("raylib-3d-physics/main.cpp")) },
        ),
        SimpleTemplate(
            id = "raylib-textured-model",
            displayName = "Textured 3D model",
            description = "raylib: a detailed glTF model with textures and real materials to turn around.",
            details = "Loads assets/flight_helmet.glb, a pilot's helmet with 95,000 triangles and six materials (leather, " +
                "rubber, metal, wood, plastic and glass), and shows it: drag to turn, pinch to zoom. A short shader uses " +
                "the color, normal, roughness, metal and occlusion textures. Change one line to show your own .glb. The " +
                "IDE's model viewer opens the same file with a tap in the explorer. The model is Khronos' Flight Helmet (CC0).",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.C),
            packages = listOf("raylib"),
            sources = {
                mapOf(
                    "src/main.c" to TemplateResources.read("raylib-textured-model/main.c"),
                    "src/shader.h" to TemplateResources.read("raylib-textured-model/shader.h"),
                )
            },
            assets = mapOf("assets/flight_helmet.glb" to TemplateResources.asset("raylib-textured-model/flight_helmet.glb")),
        ),
        SimpleTemplate(
            id = "gles-cube",
            displayName = "3D cube with shaders",
            description = "OpenGL ES 3 + GLM math on an SDL3 window.",
            details = "A lit, spinning cube drawn with your own GLSL shaders, vertex buffers and GLM matrices " +
                "(glm::perspective, glm::lookAt, glm::rotate). Drag to spin it. The base for learning 3D graphics " +
                "without an engine.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL3,
            languages = listOf(Language.CPP),
            packages = listOf("sdl3", "opengles", "glm"),
            sources = { mapOf("src/main.cpp" to TemplateResources.read("gles-cube/main.cpp")) },
        ),
        SimpleTemplate(
            id = "sqlite-todo",
            displayName = "To-do list (SQLite)",
            description = "Console app that keeps its data in an SQLite database.",
            details = "A terminal to-do list stored in todo.db with SQLite 3: create a table, add, finish, find and " +
                "remove tasks with prepared statements, and type any SQL query to see its rows. The C++ version " +
                "wraps the connection and statements in small RAII classes.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.CONSOLE,
            languages = C_AND_CPP,
            packages = listOf("sqlite3"),
            sources = { language -> resourceSources(language, "sqlite-todo") },
        ),
        SimpleTemplate(
            id = "raylib-paint",
            displayName = "Finger painting",
            description = "raylib + raygui: colours, brush size, undo.",
            details = "Paint with your finger on a canvas kept in a raylib render texture. raygui provides the brush " +
                "size slider and the Undo and Clear buttons. Strokes are stored as point lists in C++ vectors, so " +
                "Undo just paints the others again and the drawing survives turning the phone.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib", "raygui"),
            sources = { mapOf("src/main.cpp" to TemplateResources.read("raylib-paint/main.cpp")) },
        ),
        SimpleTemplate(
            id = "lua-console",
            displayName = "Lua scripting console",
            description = "Embed Lua 5.5 in C; interactive prompt.",
            details = "A C or C++ program that hosts the Lua interpreter: it exposes native functions to Lua, calls a " +
                "Lua function from native code, runs scripts/startup.lua (edit it without rebuilding) and opens a Lua prompt " +
                "in the terminal.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.CONSOLE,
            languages = C_AND_CPP,
            packages = listOf("lua"),
            sources = { language ->
                val startup = TemplateResources.read("lua-console/startup.lua")
                resourceSources(language, "lua-console") + mapOf(
                    "scripts/startup.lua" to
                        if (language == Language.C) startup
                        else startup.replace("main.c ", "main.cpp ").replace("inside C.", "inside C++."),
                )
            },
        ),
        SimpleTemplate(
            id = "lvgl-calculator",
            displayName = "Calculator app",
            description = "LVGL in C++: button matrix and large display.",
            details = "A calculator written in C++ with LVGL: the keys are one lv_buttonmatrix, the logic is a " +
                "plain C++ class with no LVGL code, which keeps it easy to test. Dark theme, orange accents.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL2,
            languages = listOf(Language.CPP),
            packages = listOf("sdl2", "lvgl"),
            sources = { mapOf("src/main.cpp" to TemplateResources.read("lvgl-calculator/main.cpp")) },
        ),
        SimpleTemplate(
            id = "json-contacts",
            displayName = "Contact book (JSON)",
            description = "Console app that saves its data as JSON.",
            details = "A terminal menu to list, add, search and delete contacts, stored in contacts.json with " +
                "JSON for Modern C++ (nlohmann/json). Structs convert to and from JSON with one macro.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.CONSOLE,
            languages = listOf(Language.CPP),
            packages = listOf("nlohmann-json"),
            sources = { mapOf("src/main.cpp" to TemplateResources.read("json-contacts/main.cpp")) },
        ),
        SimpleTemplate(
            id = "raylib-physics",
            displayName = "2D physics playground",
            description = "raylib + Box2D physics + raygui buttons.",
            details = "A starting point for a complete game that combines three libraries: raylib draws, Box2D " +
                "simulates falling crates and raygui adds buttons and a slider. Tap to drop crates. " +
                "Add more libraries (Lua, EnTT, JSON...) from More › Libraries.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib", "raygui", "box2d"),
            sources = { mapOf("src/main.cpp" to TemplateResources.read("raylib-physics/main.cpp")) },
        ),
        SimpleTemplate(
            id = "ecs-particles",
            displayName = "Particles with EnTT",
            description = "raylib + EnTT entity-component-system.",
            details = "Thousands of particles stored as EnTT entities with position, velocity, lifetime and colour " +
                "components, updated by small systems and drawn by raylib. Touch and drag to spray more. " +
                "Shows how games organise data with an ECS.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.NATIVE_ACTIVITY,
            languages = listOf(Language.CPP),
            packages = listOf("raylib", "entt"),
            minimumStandard = "c++20",  // EnTT 4 needs C++20
            sources = { mapOf("src/main.cpp" to TemplateResources.read("ecs-particles/main.cpp")) },
        ),
        SimpleTemplate(
            id = "lvgl-widgets-demo",
            displayName = "LVGL widgets demo",
            description = "LVGL's showcase: forms, charts and a shop page.",
            details = "Runs lv_demo_widgets(), LVGL's own demo with a profile form, an analytics dashboard " +
                "and a shop page in tabs. A quick way to see what LVGL apps look like on your phone.",
            category = TemplateCategory.EXAMPLE,
            runtime = RuntimeKind.SDL2,
            languages = C_AND_CPP,
            packages = listOf("sdl2", "lvgl"),
            sources = { language -> resourceSources(language, "lvgl-widgets-demo") },
        ),
    )

    fun byId(id: String): ProjectTemplate? = all.firstOrNull { it.id == id }

    /**
     * Templates of [category] (all categories when null) whose name, description or libraries
     * contain every word of [query], ignoring case. Keeps the order of [all].
     */
    fun search(query: String, category: TemplateCategory? = null, templates: List<ProjectTemplate> = all): List<ProjectTemplate> {
        val words = query.lowercase().split(' ', '\t').filter(String::isNotEmpty)
        return templates.filter { template ->
            (category == null || template.category == category) &&
                words.all { word -> searchText(template).contains(word) }
        }
    }

    private fun searchText(template: ProjectTemplate): String = buildString {
        append(template.displayName).append(' ')
        append(template.description).append(' ')
        append(template.id).append(' ')
        template.requiredPackages.forEach { append(it).append(' ') }
        template.languages.forEach { append(if (it == Language.C) "c " else "c++ cpp ") }
    }.lowercase()

    /** CMakeLists.txt of a Slint template: find_package(Slint) and slint_target_sources(). */
    private fun slintCmake(sources: String, slintFile: String): String =
        TemplateResources.read("slint/CMakeLists.txt")
            .replace("@SOURCES@", sources)
            .replace("@SLINT_FILE@", slintFile)
            .replace("@SLINT_HEADER@", slintFile.substringAfterLast('/').substringBeforeLast('.') + ".h")

    /** src/main.c or src/main.cpp from the template's resource folder, for the chosen language. */
    private fun resourceSources(language: Language, folder: String): Map<String, String> =
        if (language == Language.C) mapOf("src/main.c" to TemplateResources.read("$folder/main.c"))
        else mapOf("src/main.cpp" to TemplateResources.read("$folder/main.cpp"))
}

/** Template made of static files; covers every built-in template. */
class SimpleTemplate(
    override val id: String,
    override val displayName: String,
    override val description: String,
    override val details: String,
    override val category: TemplateCategory,
    override val runtime: RuntimeKind,
    override val languages: List<Language>,
    private val sources: (Language) -> Map<String, String>,
    override val buildSystems: List<BuildSystemKind> = SimpleTemplate.DEFAULT_BUILD_SYSTEMS,
    private val packages: List<String> = emptyList(),
    /** Termux packages the project also needs, downloaded on the first build (see [ProjectTemplate.downloadedPackages]). */
    override val downloadedPackages: List<String> = emptyList(),
    private val linkerFlags: List<String> = emptyList(),
    /** Oldest language standard the sources compile with; older choices are raised to it. */
    private val minimumStandard: String? = null,
    /** The template's own CMakeLists.txt, instead of the generated one. */
    private val cmakeLists: (() -> String)? = null,
    /** The template's own meson.build, instead of the generated one. */
    private val mesonBuild: (() -> String)? = null,
    /** Android permissions the exported app declares, e.g. NFC for an example that reads tags. */
    private val exportPermissions: List<String> = emptyList(),
    /** Binary files, by their path in the project (see [GeneratedProject.assets]). */
    private val assets: Map<String, TemplateAsset> = emptyMap(),
) : ProjectTemplate {

    override val requiredPackages: List<String> get() = packages

    override fun generate(projectName: String, options: ProjectOptions): GeneratedProject {
        val language = options.language.takeIf { it in languages } ?: languages.first()
        val buildSystem = options.buildSystem.takeIf { it in buildSystems } ?: buildSystems.first()
        val standards = ProjectOptions.standardsFor(language)
        val chosen = options.standard.takeIf { it in standards } ?: language.defaultStandard
        val standard = minimumStandard?.takeIf { standards.indexOf(it) > standards.indexOf(chosen) } ?: chosen
        val config = ProjectConfig(
            name = projectName,
            language = language,
            standard = standard,
            buildSystem = buildSystem,
            runtime = runtime,
            packages = packages + downloadedPackages,
            linkerFlags = linkerFlags,
            appearance = options.appearance,
        ).let { it.copy(export = it.export.copy(orientation = options.orientation, permissions = exportPermissions)) }
        val files = sources(language).toMutableMap()
        var generatedConfig = config
        when (buildSystem) {
            BuildSystemKind.CMAKE -> files["CMakeLists.txt"] = cmakeLists?.invoke() ?: TemplateSources.cmakeLists(language, standard, runtime, packages)
            BuildSystemKind.MAKE -> {
                files["Makefile"] = TemplateSources.makefile(language, standard, runtime, packages)
                generatedConfig = config.copy(artifactPath = TemplateSources.makeArtifact(runtime))
            }
            BuildSystemKind.MESON -> files["meson.build"] = mesonBuild?.invoke() ?: TemplateSources.mesonBuild(
                language, standard, runtime, packages,
                files.keys.filter { path -> MESON_SOURCES.any { path.endsWith(it) } },
                hasIncludeDir = files.keys.any { it.startsWith("include/") },
            )
            BuildSystemKind.SINGLE, BuildSystemKind.NINJA -> Unit
        }
        files[".gitignore"] = "build/\n"
        val rendered = files.mapValues { (_, content) -> content.replace("@PROJECT_NAME@", projectName) }
        return GeneratedProject(generatedConfig, rendered, assets)
    }

    companion object {
        /** Every template can be built by NativeForge itself, by CMake, by a generated Makefile or by Meson. */
        val DEFAULT_BUILD_SYSTEMS = listOf(BuildSystemKind.SINGLE, BuildSystemKind.CMAKE, BuildSystemKind.MAKE, BuildSystemKind.MESON)

        /** Files a generated meson.build compiles. */
        private val MESON_SOURCES = listOf(".c", ".cpp", ".cc", ".cxx")
    }
}
