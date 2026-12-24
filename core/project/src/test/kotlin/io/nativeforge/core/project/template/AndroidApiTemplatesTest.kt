package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** The examples that call Android's own APIs, and every template's generated files. */
class AndroidApiTemplatesTest {

    private fun generate(id: String, language: Language, buildSystem: BuildSystemKind = BuildSystemKind.SINGLE) =
        ProjectTemplates.byId(id)!!.generate("demo", ProjectOptions(language = language, buildSystem = buildSystem))

    @Test
    fun `terminal example links the NDK libraries and builds as C or C++ from one source`() {
        val c = generate("android-console", Language.C)
        val cpp = generate("android-console", Language.CPP)
        assertEquals(RuntimeKind.CONSOLE, c.config.runtime)
        assertEquals(listOf("-landroid", "-llog"), c.config.linkerFlags)
        assertEquals(c.files.getValue("src/main.c"), cpp.files.getValue("src/main.cpp"))
        val source = c.files.getValue("src/main.c")
        assertTrue("#include <android/sensor.h>" in source && "__android_log_print" in source)
        assertTrue("#define LOG_TAG \"demo\"" in source)
    }

    @Test
    fun `raylib example uses the NDK and JNI on a NativeActivity`() {
        val project = generate("android-raylib", Language.CPP)
        assertEquals(RuntimeKind.NATIVE_ACTIVITY, project.config.runtime)
        assertEquals(listOf("raylib"), project.config.packages)
        assertEquals(listOf("-landroid", "-llog"), project.config.linkerFlags)
        val source = project.files.getValue("src/main.cpp")
        assertTrue("#include <jni.h>" in source && "GetAndroidApp()" in source && "ASensorManager_createEventQueue" in source)
    }

    @Test
    fun `NFC example runs on SDL3, declares the NFC permission and calls the host's NfcReader`() {
        val c = generate("sdl3-nfc", Language.C)
        val cpp = generate("sdl3-nfc", Language.CPP)
        listOf(c, cpp).forEach { project ->
            assertEquals(RuntimeKind.SDL3, project.config.runtime)
            assertEquals(listOf("sdl3"), project.config.packages)
            assertEquals(listOf("android.permission.NFC"), project.config.export.permissions)
            assertTrue(AppPermission.NFC.isIn(project.config.export.permissions))
        }
        for (source in listOf(c.files.getValue("src/main.c"), cpp.files.getValue("src/main.cpp"))) {
            assertTrue("#include <jni.h>" in source && "SDL_GetAndroidActivity()" in source)
            // Names and signatures of feature/runner's NfcReader, which programs find by name through JNI.
            assertTrue("\"io.nativeforge.feature.runner.NfcReader\"" in source)
            listOf(
                "\"start\", \"(Landroid/app/Activity;)I\"",
                "\"stop\", \"(Landroid/app/Activity;)V\"",
                "\"status\", \"(Landroid/content/Context;)I\"",
                "\"poll\", \"()Landroid/nfc/Tag;\"",
                "\"openSettings\", \"(Landroid/app/Activity;)Z\"",
            ).forEach { method -> assertTrue(method in source, "missing $method") }
            assertTrue("getCachedNdefMessage" in source && "getTechList" in source)
            // Low-level reading: raw NDEF bytes parsed by hand, commands sent with transceive().
            assertTrue("\"toByteArray\"" in source && "\"transceive\", \"([B)[B\"" in source)
            assertTrue("\"getAtqa\"" in source && "\"getSak\"" in source && "\"getHistoricalBytes\"" in source)
            assertTrue("\"authenticateSectorWithKeyA\", \"(I[B)Z\"" in source && "\"readBlock\", \"(I)[B\"" in source)
            assertTrue("'2', 'P', 'A', 'Y', '.', 'S', 'Y', 'S', '.', 'D', 'D', 'F', '0', '1'" in source, "SELECT PPSE")
            assertTrue("SDL_RenderDebugText" in source && "SDL_SetClipboardText" in source)
            // It only reads: no method that writes to, formats or locks a tag.
            listOf("writeBlock", "writePage", "writeNdefMessage", "\"makeReadOnly\"", "\"format\"", "increment", "decrement").forEach { call ->
                assertTrue(call !in source, "the NFC example must not call $call")
            }
        }
        // The tag is read off the render thread.
        assertTrue("SDL_CreateThread(scan_thread" in c.files.getValue("src/main.c"))
        assertTrue("std::thread" in cpp.files.getValue("src/main.cpp"))
    }

    @Test
    fun `NFC toolkit is split into files, uses SDL3 and stb, and writes tags through the host's NfcReader`() {
        val project = generate("sdl3-tagshell", Language.C)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals(listOf("sdl3", "stb"), project.config.packages)
        assertTrue(AppPermission.NFC.isIn(project.config.export.permissions))
        val expected = listOf("main", "gfx", "sound", "ndef", "image", "tag", "ecc", "emv").map { "src/$it.c" } + "include/tagshell.h"
        assertEquals(expected.toSet(), project.files.keys.filter { it.startsWith("src/") || it.startsWith("include/") }.toSet())
        val all = project.files.values.joinToString("\n")
        assertTrue("@PROJECT_NAME@" !in all && "\"demo\"" in project.files.getValue("src/main.c"))
        val tag = project.files.getValue("src/tag.c")
        assertTrue("\"io.nativeforge.feature.runner.NfcReader\"" in tag)
        listOf(
            "\"start\", \"(Landroid/app/Activity;)I\"",
            "\"stop\", \"(Landroid/app/Activity;)V\"",
            "\"status\", \"(Landroid/content/Context;)I\"",
            "\"poll\", \"()Landroid/nfc/Tag;\"",
            "\"openSettings\", \"(Landroid/app/Activity;)Z\"",
            "\"writeNdefMessage\", \"(Landroid/nfc/NdefMessage;)V\"",
            "\"makeReadOnly\", \"()Z\"",
            "\"transceive\", \"([B)[B\"",
        ).forEach { method -> assertTrue(method in tag, "missing $method") }
        // Tags are handled off the render thread; NXP's public key checks the originality signature.
        assertTrue("SDL_CreateThread(tag_thread" in tag)
        assertTrue("494E1A386D3D3CFE3DC10E5DE68A499B1C202DB5B132393E89ED19FE5BE8BC61" in project.files.getValue("src/ecc.c"))
        // Irreversible jobs need a held confirmation; AUTHLIM stays 0 so a wrong password never destroys the tag.
        val main = project.files.getValue("src/main.c")
        assertTrue("HOLD 3 S TO CONFIRM" in main && "open_confirm(JOB_LOCK" in main && "open_confirm(JOB_SET_PASSWORD" in main)
        assertTrue("AUTHLIM 0" in tag)
        // Pictures: stb_image decodes, the PNG encoder and the synthesizer are the program's own.
        assertTrue("#include <stb_image.h>" in project.files.getValue("src/image.c"))
        assertTrue("SDL_OpenAudioDeviceStream" in project.files.getValue("src/sound.c"))
        // Tablet rule: the short side counts as at most 480 dp, text-heavy pages keep a 540-unit column.
        val gfx = project.files.getValue("src/gfx.c")
        assertTrue("480.0f * SDL_max(1.0f, SDL_GetWindowDisplayScale" in gfx && "U(540)" in main)
        // Bank cards: PPSE first, public data only, the number masked until the person asks.
        val emv = project.files.getValue("src/emv.c")
        assertTrue("'2', 'P', 'A', 'Y', '.', 'S', 'Y', 'S', '.', 'D', 'D', 'F', '0', '1'" in emv && "0x80, 0xA8" in emv)
        assertTrue("read_payment_card();" in tag && "Show the full card number" in main)
        // SDL_min/SDL_max evaluate an argument twice: a JNI call inside one ran twice and the second
        // used a byte[] the first had deleted, crashing ART on the first real tag.
        val twice = Regex("""SDL_(min|max|clamp)\([^;]*(->\w+\(|copy_array\(|tech_\w+\(|message_bytes\()""")
        project.files.filterKeys { it.endsWith(".c") }.forEach { (path, source) ->
            source.lineSequence().forEachIndexed { index, line ->
                assertTrue(!twice.containsMatchIn(line), "$path:${index + 1} calls JNI inside SDL_min/SDL_max: $line")
            }
        }
    }

    @Test
    fun `old phone camera reads frames with the NDK camera API and saves what its filter made`() {
        val project = generate("sdl3-pixelcam", Language.C)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals(listOf("sdl3", "stb"), project.config.packages)
        assertEquals(listOf("-lcamera2ndk", "-lmediandk", "-landroid", "-llog"), project.config.linkerFlags)
        assertEquals(listOf("android.permission.CAMERA"), project.config.export.permissions)
        val expected = listOf("main", "camera", "filter", "photos").map { "src/$it.c" } + "include/pixelcam.h"
        assertEquals(expected.toSet(), project.files.keys.filter { it.startsWith("src/") || it.startsWith("include/") }.toSet())
        assertEquals(project.files.keys, generate("sdl3-pixelcam", Language.CPP).files.keys)

        // Camera2 through C, given back when the app goes to the background.
        val camera = project.files.getValue("src/camera.c")
        assertTrue("ACameraManager_openCamera" in camera && "AImageReader_acquireLatestImage" in camera && "AImage_getPlanePixelStride" in camera)
        val main = project.files.getValue("src/main.c")
        assertTrue("SDL_RequestAndroidPermission(\"android.permission.CAMERA\"" in main && "SDL_EVENT_WILL_ENTER_BACKGROUND" in main)
        assertTrue("@PROJECT_NAME@" !in main && "SDL_CreateWindowAndRenderer(\"demo\"" in main)
        // The filter is plain C, so the viewfinder and the saved photo go through the same code.
        val filter = project.files.getValue("src/filter.c")
        assertTrue("SDL3/" !in filter && "demosaic" in filter && "stbi_write_jpg_to_func" in filter)
        val photos = project.files.getValue("src/photos.c")
        assertTrue("\"io.nativeforge.feature.runner.FileOpener\"" in photos && "MediaStore\$Images\$Media" in photos)
    }

    @Test
    fun `network scanner is split into C++ files on raylib, exports network permissions and reaches Android through JNI`() {
        val project = generate("raylib-netscan", Language.CPP)
        assertEquals(RuntimeKind.NATIVE_ACTIVITY, project.config.runtime)
        assertEquals(listOf("raylib"), project.config.packages)
        assertEquals(listOf("-landroid", "-llog"), project.config.linkerFlags)
        assertTrue(AppPermission.INTERNET.isIn(project.config.export.permissions))
        assertTrue("android.permission.ACCESS_WIFI_STATE" in project.config.export.permissions)
        val sources = listOf("main", "ui", "sound", "net", "discovery", "fingerprint", "ports", "speedtest", "platform", "oui")
        val expected = sources.map { "src/$it.cpp" } + "include/netspecter.h" + "include/ui.h"
        assertEquals(expected.toSet(), project.files.keys.filter { it.startsWith("src/") || it.startsWith("include/") }.toSet())
        val all = project.files.values.joinToString("\n")
        assertTrue("@PROJECT_NAME@" !in all && "InitWindow(0, 0, \"demo\")" in project.files.getValue("src/main.cpp"))

        // Android through JNI: Wi-Fi details, the active network, traffic counters, HTTPS for the speed test.
        val platform = project.files.getValue("src/platform.cpp")
        listOf(
            "\"getConnectionInfo\", \"()Landroid/net/wifi/WifiInfo;\"",
            "\"getLinkProperties\", \"(Landroid/net/Network;)Landroid/net/LinkProperties;\"",
            "\"getTotalRxBytes\", \"()J\"",
            "\"setPrimaryClip\", \"(Landroid/content/ClipData;)V\"",
            "env->FindClass(\"java/net/URL\")",
            "\"setFixedLengthStreamingMode\", \"(J)V\"",
        ).forEach { call -> assertTrue(call in platform, "missing $call") }
        assertTrue("DetachCurrentThread" in platform && "PushLocalFrame" in platform)

        // Discovery: unprivileged ping sockets, NetBIOS, mDNS and SSDP by unicast reply, the ARP table with its fallback.
        val net = project.files.getValue("src/net.cpp")
        assertTrue("SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_ICMP" in net && "\"/proc/net/arp\"" in net && "RTM_GETNEIGH" in net)
        val discovery = project.files.getValue("src/discovery.cpp")
        assertTrue("0xE00000FBu" in discovery && "M-SEARCH * HTTP/1.1" in discovery && "put16(out, 0x21);  // NBSTAT" in discovery)
        assertTrue("\"_googlecast._tcp\"" in discovery && "unicastResponse ? 0x8001 : 0x0001" in discovery)
        // Reverse lookups of LAN addresses never go to public resolvers.
        assertTrue("if (isPrivate(server)) resolvers.push_back(server);" in discovery)
        // Every guess keeps its evidence, so the details screen can say why.
        val fingerprint = project.files.getValue("src/fingerprint.cpp")
        assertTrue("62078" in fingerprint && "AppleTV11,1" in fingerprint && "d.evidence = std::move(s.evidence);" in fingerprint)
        // The vendor table is IEEE data: Apple's first prefix is 00:03:93.
        val oui = project.files.getValue("src/oui.cpp")
        assertTrue("{\"Apple\"," in oui && "\"000393" in oui && "IEEE MA-L registry" in oui)

        // Looks and sound: the CRT shader for GLES 2 and desktop GL, synthesized effects, the tablet rule.
        val ui = project.files.getValue("src/ui.cpp")
        assertTrue("#version 100" in ui && "#version 330" in ui && "LoadShaderFromMemory(nullptr" in ui)
        assertTrue("480.0f * density" in ui)
        assertTrue("SetAudioStreamCallback(stream, fill)" in project.files.getValue("src/sound.cpp"))
        // Speed test: Cloudflare's endpoints, several streams, bufferbloat graded from loaded latency.
        val speed = project.files.getValue("src/speedtest.cpp")
        assertTrue("speed.cloudflare.com" in speed && "__down?bytes=" in speed && "/__up" in speed && "bufferbloatGrade" in speed)
    }

    @Test
    fun `Fieldbook uses Android only through the android-bridge library and exports its permissions`() {
        val project = generate("sdl3-fieldbook", Language.CPP)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertTrue("android-bridge" in project.config.packages)
        listOf(AppPermission.LOCATION, AppPermission.NOTIFICATIONS, AppPermission.VIBRATE, AppPermission.BIOMETRIC)
            .forEach { assertTrue(it.isIn(project.config.export.permissions), it.name) }
        val all = project.files.filterKeys { it.startsWith("src/") || it.startsWith("include/") }.values.joinToString("\n")
        assertTrue("@PROJECT_NAME@" !in all)
        listOf("JNIEnv", "FindClass", "jni.h").forEach { assertTrue(it !in all, "the example must not need $it") }
        // It shows every part of the library.
        listOf("nf::poll()", "nf::toast", "nf::dialog::input", "nf::files::pick", "nf::files::save", "nf::speech::listen", "nf::speech::speak",
            "nf::notify::show", "nf::location::get", "nf::biometric::ask", "nf::haptics::play", "nf::clipboard::set", "nf::device::battery")
            .forEach { assertTrue(it in all, "missing $it") }
    }

    @Test
    fun `Bluetooth scanner is split into C++ files on raylib, exports Bluetooth and Location and drives the host's BluetoothScanner`() {
        val project = generate("raylib-bluetooth", Language.CPP)
        assertEquals(RuntimeKind.NATIVE_ACTIVITY, project.config.runtime)
        assertEquals(listOf("raylib"), project.config.packages)
        assertEquals(listOf("-landroid", "-llog"), project.config.linkerFlags)
        assertTrue(AppPermission.BLUETOOTH.isIn(project.config.export.permissions))
        assertTrue(AppPermission.LOCATION.isIn(project.config.export.permissions), "scan results need location without neverForLocation")
        val sources = listOf("main", "screens", "detail", "ui", "adv", "names", "oui", "devices", "gatt", "platform", "demo")
        val expected = sources.map { "src/$it.cpp" } + listOf("include/halo.h", "include/ui.h", "include/app.h")
        assertEquals(expected.toSet(), project.files.keys.filter { it.startsWith("src/") || it.startsWith("include/") }.toSet())
        val all = project.files.values.joinToString("\n")
        assertTrue("@PROJECT_NAME@" !in all && "InitWindow(0, 0, \"demo\")" in project.files.getValue("src/main.cpp"))

        // The host helper, found through the activity's class loader, with its public signatures.
        val platform = project.files.getValue("src/platform.cpp")
        assertTrue("\"io.nativeforge.feature.runner.BluetoothScanner\"" in platform && "\"loadClass\"" in platform)
        listOf(
            "\"status\", \"(Landroid/content/Context;)I\"",
            "\"start\", \"(Landroid/app/Activity;IZ)I\"",
            "\"stop\", \"(Landroid/app/Activity;)V\"",
            "\"pollLe\", \"()Landroid/bluetooth/le/ScanResult;\"",
            "\"pollClassic\", \"()Landroid/content/Intent;\"",
            "\"requestPermissions\", \"(Landroid/app/Activity;)V\"",
            "\"openSettings\", \"(Landroid/app/Activity;I)Z\"",
            "\"inspect\", \"(Landroid/app/Activity;Ljava/lang/String;Z)Z\"",
            "\"inspection\", \"()Ljava/lang/String;\"",
            "\"lastError\", \"()I\"",
        ).forEach { method -> assertTrue(method in platform, "missing $method") }
        // Results are read with Android's own classes on a worker thread, in local frames.
        assertTrue("\"getScanRecord\", \"()Landroid/bluetooth/le/ScanRecord;\"" in platform && "\"isLegacy\", \"()Z\"" in platform)
        assertTrue("\"getPrimaryPhy\", \"()I\"" in platform && "\"isLe2MPhySupported\", \"()Z\"" in platform)
        assertTrue("PushLocalFrame" in platform && "AttachCurrentThread" in platform && "DetachCurrentThread" in platform)
        // It only listens and reads: nothing writes to another device.
        listOf("writeCharacteristic", "writeDescriptor", "createBond", "startAdvertising").forEach { call ->
            assertTrue(call !in all, "the Bluetooth example must not call $call")
        }

        // Advertising formats from their specifications.
        val adv = project.files.getValue("src/adv.cpp")
        assertTrue("0x02 && length == 0x15" in adv, "iBeacon")
        assertTrue("d[0] != 0xBE || d[1] != 0xAC" in adv, "AltBeacon")
        assertTrue("\"http://www.\", \"https://www.\", \"http://\", \"https://\"" in adv, "Eddystone URL schemes")
        assertTrue("(power >> 5) + 1600" in adv, "Ruuvi RAWv2 battery")
        // The SIG base UUID and Apple's company identifier.
        assertTrue("0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB" in adv)
        assertTrue("{0x004C, \"Apple\"}" in project.files.getValue("src/names.cpp"))
        assertTrue("IEEE MA-L registry" in project.files.getValue("src/oui.cpp"))
        // Tablet rule and antialiasing.
        assertTrue("480.0f * density" in project.files.getValue("src/ui.cpp"))
        assertTrue("FLAG_MSAA_4X_HINT" in project.files.getValue("src/main.cpp"))
    }

    @Test
    fun `Documents example writes with plain file APIs, asks for storage and exports the Shared storage permission`() {
        val c = generate("sdl3-documents", Language.C)
        val cpp = generate("sdl3-documents", Language.CPP)
        listOf(c, cpp).forEach { project ->
            assertEquals(RuntimeKind.SDL3, project.config.runtime)
            assertEquals(listOf("sdl3"), project.config.packages)
            assertTrue(AppPermission.STORAGE.isIn(project.config.export.permissions))
        }
        val cSource = c.files.getValue("src/main.c")
        val cppSource = cpp.files.getValue("src/main.cpp")
        assertTrue("fopen(path, \"w\")" in cSource && "fopen(path, \"a\")" in cSource && "mkdir(" in cSource)
        assertTrue("std::ofstream" in cppSource && "fs::create_directories" in cppSource)
        for (source in listOf(cSource, cppSource)) {
            assertTrue("#include <jni.h>" in source)
            assertTrue("\"getExternalStoragePublicDirectory\", \"(Ljava/lang/String;)Ljava/io/File;\"" in source)
            assertTrue("SDL_RequestAndroidPermission(\"android.permission.WRITE_EXTERNAL_STORAGE\"" in source)
            assertTrue("\"targetSdkVersion\", \"I\"" in source)
            // The folder inside Documents is named after the project.
            assertTrue("\"demo\"" in source && "@PROJECT_NAME@" !in source)
        }
    }

    @Test
    fun `file explorer browses with POSIX or std filesystem and exports storage and all files access`() {
        val c = generate("sdl3-file-explorer", Language.C)
        val cpp = generate("sdl3-file-explorer", Language.CPP)
        listOf(c, cpp).forEach { project ->
            assertEquals(RuntimeKind.SDL3, project.config.runtime)
            assertEquals(listOf("sdl3"), project.config.packages)
            assertTrue(AppPermission.STORAGE.isIn(project.config.export.permissions))
            assertTrue(AppPermission.ALL_FILES.isIn(project.config.export.permissions))
        }
        val cSource = c.files.getValue("src/main.c")
        val cppSource = cpp.files.getValue("src/main.cpp")
        assertTrue("opendir(" in cSource && "readdir(" in cSource && "remove(path)" in cSource)
        assertTrue("fs::directory_iterator" in cppSource && "fs::remove(" in cppSource)
        for (source in listOf(cSource, cppSource)) {
            assertTrue("\"isExternalStorageManager\", \"()Z\"" in source)
            assertTrue("\"android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION\"" in source)
            assertTrue("\"android.permission.READ_EXTERNAL_STORAGE\"" in source)
            assertTrue("SDL_ShowMessageBox" in source, "deleting asks first")
        }
    }

    @Test
    fun `expert file manager is split into C++ files, reads archives itself and hands files to the host's FileOpener`() {
        val project = generate("sdl3-inode", Language.CPP)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals(listOf("sdl3", "sdl3-image", "sdl3-ttf"), project.config.packages)
        assertTrue(AppPermission.STORAGE.isIn(project.config.export.permissions))
        assertTrue(AppPermission.ALL_FILES.isIn(project.config.export.permissions))
        val headers = listOf("common", "inflate", "archive", "fileops", "jobs", "platform", "ui", "app")
        val sources = listOf("common", "inflate", "archive", "zip", "tar", "fileops", "jobs", "platform", "ui", "app", "dialogs", "viewers", "main")
        val expected = headers.map { "include/$it.h" } + sources.map { "src/$it.cpp" }
        assertEquals(expected.toSet(), project.files.keys.filter { it.startsWith("src/") || it.startsWith("include/") }.toSet())
        val all = project.files.values.joinToString("\n")
        assertTrue("@PROJECT_NAME@" !in all && "\"demo\"" in project.files.getValue("src/main.cpp"))

        // Open with and Share go through feature/runner's FileOpener, found by name through JNI.
        val platform = project.files.getValue("src/platform.cpp")
        assertTrue("\"io.nativeforge.feature.runner.FileOpener\"" in platform)
        assertTrue("\"(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I\"" in platform)
        assertTrue("callFileOpener(\"open\"" in platform && "callFileOpener(\"share\"" in platform)
        assertTrue("\"isExternalStorageManager\", \"()Z\"" in platform)
        assertTrue("\"android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION\"" in platform)

        // Archives: no zlib (desktop builds need nothing more), APKs are zips with a signing block.
        assertTrue("zlib" !in project.files.filterKeys { it.startsWith("src/") }.values.joinToString("\n").lowercase().let { text ->
            text.lineSequence().filter { it.startsWith("#include") }.joinToString("\n")
        })
        assertTrue("\"APK Sig Block 42\"" in project.files.getValue("src/zip.cpp"))
        // Extraction never leaves the destination and never creates links.
        assertTrue("if (part == \"..\") return false;" in project.files.getValue("src/archive.cpp"))
        listOf("src/archive.cpp", "src/zip.cpp", "src/tar.cpp").forEach { path ->
            assertTrue("symlink(" !in project.files.getValue(path), "$path must not create symlinks")
        }
        // Black with one amber accent.
        assertTrue("accent{255, 176, 0, 255}" in project.files.getValue("include/ui.h"))
    }

    @Test
    fun `templates without permissions export none`() {
        assertEquals(emptyList(), generate("sdl3-snake", Language.C).config.export.permissions)
    }

    @Test
    fun `linker flags survive every build system`() {
        BuildSystemKind.entries.filter { it in SimpleTemplate.DEFAULT_BUILD_SYSTEMS }.forEach { system ->
            assertEquals(listOf("-landroid", "-llog"), generate("android-console", Language.C, system).config.linkerFlags)
        }
    }

    @Test
    fun `every template generates its files for every language it offers`() {
        ProjectTemplates.all.forEach { template ->
            template.languages.forEach { language ->
                val project = template.generate("demo", ProjectOptions(language = language))
                val sources = project.files.filterKeys { it.startsWith("src/") }
                assertTrue(sources.isNotEmpty(), "${template.id} ($language) has no sources")
                sources.forEach { (path, text) -> assertTrue(text.isNotBlank(), "${template.id}: $path is empty") }
            }
        }
    }
}
