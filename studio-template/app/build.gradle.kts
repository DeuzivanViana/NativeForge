import com.android.build.api.variant.ApplicationAndroidComponentsExtension
import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// Your own signing key: copy keystore.properties.example to keystore.properties and fill it in.
val keystore = Properties().apply {
    rootProject.file("keystore.properties").takeIf { it.isFile }?.inputStream()?.use(::load)
}

// Gives CMake the same libraries, flags and variables as NativeForge. It reads the build type, so
// that one goes before it.
fun nativeForgeBuild(type: String, vararg more: String) =
    listOf("-DCMAKE_BUILD_TYPE=$type", "-C", rootProject.file("nativeforge/nativeforge.cmake").invariantSeparatorsPath) + more

android {
    // The package of LauncherActivity and the resources, not the app's id (that is applicationId).
    namespace = "io.nativeforge.runtime.template"
    compileSdk = @COMPILE_SDK@
    ndkVersion = "@NDK_VERSION@"

    defaultConfig {
        applicationId = "@APPLICATION_ID@"
        minSdk = @MIN_SDK@
        targetSdk = @TARGET_SDK@
        versionCode = @VERSION_CODE@
        versionName = "@VERSION_NAME@"

        externalNativeBuild.cmake {
            arguments += listOf(
                "-DANDROID_STL=c++_shared",
                // NativeForge compiles for API 24 and does not turn format warnings into errors.
                "-DANDROID_PLATFORM=android-24",
                "-DANDROID_DISABLE_FORMAT_STRING_CHECKS=TRUE",
            )
@CMAKE_TARGETS@        }
    }

    externalNativeBuild.cmake {
        path = file("@CMAKE_LISTS@")
        version = "@CMAKE_VERSION@"
    }

    // One APK per architecture and one for all of them. Remove an architecture you don't need.
    splits.abi {
        isEnable = true
        reset()
        include("arm64-v8a", "armeabi-v7a", "x86_64")
        isUniversalApk = true
    }

    signingConfigs {
        if (!keystore.isEmpty) {
            create("release") {
                storeFile = rootProject.file(keystore.getProperty("storeFile"))
                storePassword = keystore.getProperty("storePassword")
                keyAlias = keystore.getProperty("keyAlias")
                keyPassword = keystore.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        debug {
            externalNativeBuild.cmake.arguments += nativeForgeBuild("Debug"@DEBUG_PRESET@)
        }
        release {
            externalNativeBuild.cmake.arguments += nativeForgeBuild("Release"@RELEASE_PRESET@)
            isMinifyEnabled = true
            // No isShrinkResources: Gradle cannot shrink the resources of an app bundle while it also
            // makes one APK per architecture (issuetracker.google.com/402800800), and there are only a few.
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            // Without keystore.properties the release is signed with this computer's debug key:
            // it installs, but stores refuse it and it cannot update an app signed with another key.
            signingConfig = signingConfigs.getByName(if (keystore.isEmpty) "debug" else "release")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    // The project's assets/ folder goes in whole, hidden files included.
    androidResources.ignoreAssetsPattern = "!.git:!.svn:!.DS_Store"

    packaging {
        // Programs are started by their path, so native libraries must be extracted on install.
        jniLibs.useLegacyPackaging = true
        // The runtime's own, built for 16 KB memory pages, instead of the one in Termux's library.
        // Named by architecture, because pickFirsts wins over excludes.
        jniLibs.pickFirsts += listOf("arm64-v8a", "armeabi-v7a", "x86_64").map { "**/$it/libtermux.so" }
        jniLibs.excludes += "**/libnativeforge_crash.so"
        // The terminal library has 32-bit x86 too, but the program does not: the app must not claim to run there.
        jniLibs.excludes += "**/x86/*.so"
        resources.excludes += setOf(
            "kotlin/**",
            "DebugProbesKt.bin",
            "kotlin-tooling-metadata.json",
            "META-INF/*.kotlin_module",
            "META-INF/*.version",
            "META-INF/versions/**",
        )
    }

    // The app's files are read by the program it runs, not by people: keep lint out of the build.
    lint.checkReleaseBuilds = false
}

kotlin {
    compilerOptions.jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
}

/** Copies the project's `assets/` folder into the app as `assets/assets/`, where the program's host looks for it. */
abstract class ProjectAssetsTask : DefaultTask() {
    @get:InputFiles
    @get:PathSensitive(PathSensitivity.RELATIVE)
    abstract val assets: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val outputDirectory: DirectoryProperty

    @get:Inject
    abstract val files: FileSystemOperations

    @TaskAction
    fun copy() {
        files.sync {
            from(assets) { into("assets") }
            into(outputDirectory)
        }
    }
}

@PROJECT_ASSETS@dependencies {
    implementation(project(":runtime:runner"))
    implementation(project(":runtime:terminal"))
}
