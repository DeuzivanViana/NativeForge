package io.nativeforge.app

import android.content.Context
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import io.nativeforge.app.signing.PasswordVault
import io.nativeforge.core.export.ApkExporter
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.vcs.GitClient
import io.nativeforge.core.vcs.GitIdentity
import io.nativeforge.core.vcs.log
import kotlinx.coroutines.runBlocking
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File
import java.util.zip.ZipFile
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertTrue

/**
 * What the IDE does with the Java and Android libraries of the device, which differ between
 * Android versions: a method that only newer ones have compiles, passes the JVM tests and fails here.
 */
@RunWith(AndroidJUnit4::class)
class DeviceServicesTest {
    private val context: Context = InstrumentationRegistry.getInstrumentation().targetContext
    private val container = (context.applicationContext as NativeForgeApplication).container

    @Test
    fun gitKeepsAHistory() {
        val directory = File(context.cacheDir, "git-test").apply { deleteRecursively(); mkdirs() }
        val git = GitClient(File(context.cacheDir, "git-home").apply { mkdirs() })
        git.init(directory)
        val source = File(directory, "main.c").apply { writeText("int main(void) { return 0; }\n") }
        git.commitAll(directory, "First", GitIdentity("Tester", "tester@example.com"))
        source.appendText("/* changed */\n")
        assertTrue("+/* changed */" in git.diff(directory, "main.c"))
        git.commitAll(directory, "Second", GitIdentity("Tester", "tester@example.com"))
        assertEquals(listOf("Second", "First"), git.log(directory).map { it.message })
    }

    @Test
    fun savedPasswordsCanBeReadBack() {
        val vault = PasswordVault("nativeforge-test")
        assertContentEquals("secret".toCharArray(), vault.decrypt(vault.encrypt("secret".toCharArray())))
    }

    @Test
    fun theExportPreviewFindsTheDefaultIcon() {
        assertTrue(assertNotNull(ApkExporter.defaultIconForeground(container.runtimeTemplateApk())).isNotEmpty())
    }

    /** With the template in the installed APK, and the largest example. */
    @Test
    fun aProjectIsExportedForAndroidStudio() = runBlocking {
        val folder = File(context.cacheDir, "studio-test").apply { deleteRecursively(); mkdirs() }
        val source = ProjectTemplates.all.first { it.id == "sdl3-kortavo" }
        val project = assertNotNull(FileSystemProjectRepository(File(folder, "projects")).create("Kortavo", source).getOrNull())
        val result = container.exportStudio.export(project, project.config.export, container::studioTemplate, folder)
        val export = assertNotNull(result.getOrNull(), result.errorOrNull()?.message)
        assertEquals(emptyList(), export.missingPackages)
        ZipFile(export.zip).use { zip ->
            listOf("gradlew", "app/build.gradle.kts", "nativeforge/project.cmake", "app/src/main/cpp/CMakeLists.txt").forEach {
                assertNotNull(zip.getEntry("Kortavo/$it"), it)
            }
        }
    }
}
