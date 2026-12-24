import com.android.build.api.variant.ApplicationAndroidComponentsExtension
import com.android.build.api.variant.HasUnitTestBuilder
import io.nativeforge.buildlogic.BundledPackagesTask
import io.nativeforge.buildlogic.IdeAbi
import io.nativeforge.buildlogic.NativeForgeConfig
import java.util.zip.ZipEntry
import java.util.zip.ZipFile
import java.util.zip.ZipOutputStream

plugins {
    alias(libs.plugins.nativeforge.android.application)
    alias(libs.plugins.nativeforge.android.compose)
    alias(libs.plugins.kotlin.serialization)
}

android {
    namespace = "io.nativeforge.app"
    // Robolectric tests (the workspace and Settings screens) need the app's resources.
    testOptions.unitTests.isIncludeAndroidResources = true

    defaultConfig {
        applicationId = "io.github.deuzivanviana.nativeforge"
        versionCode = 31
        versionName = "0.17.0"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"

        // URL of the Android-targeted library index (see packages/README.md).
        // Override with -Pnativeforge.packageIndexUrl=... ; empty disables that source.
        val packageIndexUrl = providers.gradleProperty("nativeforge.packageIndexUrl").getOrElse("")
        buildConfigField("String", "PACKAGE_INDEX_URL", "\"$packageIndexUrl\"")
    }

    buildFeatures {
        buildConfig = true
    }

    // One APK per CPU architecture (see IdeAbi): each carries only its native libraries and
    // its bundled packages (BundledPackagesTask below). Tasks: assembleArm64Release,
    // assembleArmRelease, assembleX86_64Release.
    flavorDimensions += IdeAbi.DIMENSION
    productFlavors {
        IdeAbi.values().forEach { abi ->
            create(abi.flavorName) {
                dimension = IdeAbi.DIMENSION
                isDefault = abi == IdeAbi.DEFAULT
                ndk.abiFilters += abi.androidAbi
                // The ABI the app runs as (AppContainer.abi): an armeabi-v7a APK on a 64-bit phone
                // runs as a 32-bit process, although Build.SUPPORTED_ABIS starts with arm64-v8a.
                buildConfigField("String", "ABI", "\"${abi.androidAbi}\"")
            }
        }
    }

    buildTypes {
        release {
            // Shrinks the libraries' unused code (Kotlin, AndroidX, Compose, Material icons);
            // the IDE's own classes and reflective libraries are kept (proguard-rules.pro).
            isMinifyEnabled = true
            // No resource shrinking: SDL and other hosts look resources up by name at run time.
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
        // The IDE at a current target SDK (docs/superpowers/specs/2026-12-24-linker-exec-design.md).
        // Its own application id: it installs beside the normal IDE, with its own data.
        create("preview") {
            initWith(getByName("release"))
            matchingFallbacks += "release"
            applicationIdSuffix = ".preview"
            versionNameSuffix = "-preview"
        }
    }

    packaging {
        resources.excludes += setOf("META-INF/versions/9/OSGI-INF/MANIFEST.MF", "META-INF/DEPENDENCIES")
    }
}

/**
 * Puts the runtime template (used by "Export") into a generated assets directory:
 * `assets/runtime/template.apk`, and `assets/runtime/bundle-skeleton.zip`, the template's
 * app bundle without `base/dex/` and `base/lib/`. Those are byte for byte the same as in
 * the APK, so the exporter takes them from there and the IDE carries them only once.
 */
abstract class CopyRuntimeTemplateTask : DefaultTask() {
    @get:InputFiles
    abstract val templateApkDirectory: ConfigurableFileCollection

    @get:InputFiles
    abstract val templateBundleDirectory: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val outputDirectory: DirectoryProperty

    @TaskAction
    fun copy() {
        val apk = templateApkDirectory.asFileTree.matching { include("*.apk") }.singleFile
        val bundle = templateBundleDirectory.asFileTree.matching { include("*.aab") }.singleFile
        val target = outputDirectory.get().asFile.resolve("runtime").apply { deleteRecursively(); mkdirs() }
        apk.copyTo(target.resolve("template.apk"), overwrite = true)
        ZipFile(bundle).use { source ->
            ZipOutputStream(target.resolve("bundle-skeleton.zip").outputStream().buffered()).use { out ->
                source.entries().asSequence()
                    .filterNot { it.isDirectory || it.name.startsWith("base/dex/") || it.name.startsWith("base/lib/") || it.name.startsWith("META-INF/") }
                    .forEach { entry ->
                        out.putNextEntry(ZipEntry(entry.name))
                        source.getInputStream(entry).use { it.copyTo(out) }
                        out.closeEntry()
                    }
            }
        }
    }
}

val copyRuntimeTemplate = tasks.register<CopyRuntimeTemplateTask>("copyRuntimeTemplate") {
    dependsOn(":runtime-template:assembleRelease", ":runtime-template:bundleRelease")
    templateApkDirectory.from(project(":runtime-template").layout.buildDirectory.dir("outputs/apk/release"))
    templateBundleDirectory.from(project(":runtime-template").layout.buildDirectory.dir("outputs/bundle/release"))
}

// -Pnativeforge.debugAsPreview=true gives the debug build the preview's target SDK and manifest, for
// the instrumented test of how programs start there (src/androidTest).
val debugAsPreview = providers.gradleProperty("nativeforge.debugAsPreview").map(String::toBoolean).getOrElse(false)
if (debugAsPreview) android.sourceSets.getByName("debug").manifest.srcFile("src/preview/AndroidManifest.xml")

extensions.configure<ApplicationAndroidComponentsExtension> {
    beforeVariants { variant ->
        if (variant.buildType == "preview" || (debugAsPreview && variant.buildType == "debug")) {
            variant.targetSdk = NativeForgeConfig.PREVIEW_TARGET_SDK
        }
        // The JVM tests don't depend on the architecture: run them for one flavor only.
        if (variant.flavorName != IdeAbi.DEFAULT.flavorName) (variant as HasUnitTestBuilder).enableUnitTest = false
    }
    onVariants { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(copyRuntimeTemplate, CopyRuntimeTemplateTask::outputDirectory)

        // assets/packages/ with this flavor's architecture only (source: app/bundled-packages/).
        val abi = IdeAbi.forFlavor(variant.flavorName)
        val bundledPackages = tasks.register<BundledPackagesTask>("bundledPackages${variant.name.replaceFirstChar(Char::uppercase)}") {
            packagesDirectory.set(layout.projectDirectory.dir("bundled-packages"))
            architecture.set(abi.packagesArch)
        }
        variant.sources.assets?.addGeneratedSourceDirectory(bundledPackages, BundledPackagesTask::outputDirectory)
    }
}

dependencies {
    implementation(projects.core.common)
    implementation(projects.core.project)
    implementation(projects.core.toolchain)
    implementation(projects.core.build)
    implementation(projects.core.packages)
    implementation(projects.core.export)
    implementation(projects.core.vcs)
    implementation(projects.core.lsp)
    implementation(projects.core.codeintel)
    implementation(projects.core.assets)
    implementation(projects.core.remote)
    implementation(projects.core.usecases)
    implementation(projects.core.ui)
    implementation(projects.feature.editor)
    implementation(projects.feature.terminal)
    implementation(projects.feature.runner)
    implementation(projects.feature.exec)
    implementation(projects.feature.assets)

    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.lifecycle.viewmodel.compose)
    implementation(libs.androidx.navigation.compose)
    implementation(libs.androidx.profileinstaller)
    implementation(libs.kotlinx.coroutines.android)
    implementation(libs.kotlinx.serialization.json)
    // QR code of the remote access address (Apache-2.0, pure Java).
    implementation(libs.zxing.core)

    testImplementation(libs.junit)
    testImplementation(libs.kotlin.test)
    testImplementation(libs.kotlinx.coroutines.test)
    testImplementation(libs.robolectric)
    testImplementation(platform(libs.compose.bom))
    testImplementation(libs.compose.ui.test.junit4)
    testImplementation(libs.compose.ui.test.manifest)

    // :feature:editor exposes the editor without a version, which its BOM gives.
    androidTestImplementation(platform(libs.sora.editor.bom))
    androidTestImplementation(libs.kotlin.test)
    androidTestImplementation(libs.androidx.test.runner)
    androidTestImplementation(libs.androidx.test.junit)
}

tasks.withType<Test>().configureEach {
    // Robolectric downloads its Android jar (150 MB) itself while the tests run, from
    // repo1.maven.org by default, which answers CI with "429 Too Many Requests". Google's
    // mirror of Maven Central serves the same files without that limit.
    systemProperty("robolectric.dependency.repo.url", "https://maven-central.storage-download.googleapis.com/maven2")
    // Print the exception message, not just its class, when a test fails.
    testLogging.exceptionFormat = org.gradle.api.tasks.testing.logging.TestExceptionFormat.FULL
}
