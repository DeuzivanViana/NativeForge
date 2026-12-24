plugins {
    alias(libs.plugins.nativeforge.android.library)
}

android {
    namespace = "io.nativeforge.feature.runner"
    ndkVersion = libs.versions.ndk.get()

    testOptions.unitTests.isIncludeAndroidResources = true

    defaultConfig {
        externalNativeBuild {
            cmake {
                arguments += "-DANDROID_STL=none"
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
}

dependencies {
    api(projects.core.project)
    implementation(projects.feature.metrics)
    implementation(libs.kotlinx.serialization.json)
    implementation(libs.androidx.core.ktx)
    testImplementation(libs.junit)
    testImplementation(libs.kotlin.test)
    testImplementation(libs.robolectric)
}

// BridgeSignaturesTest compares the Kotlin bridge with the C library that calls it.
tasks.withType<Test>().configureEach {
    inputs.dir(rootProject.file("packages/android-bridge")).withPropertyName("androidBridgeSources")
    // As in app: Google's mirror does not refuse CI's downloads of Robolectric's Android jar.
    systemProperty("robolectric.dependency.repo.url", "https://maven-central.storage-download.googleapis.com/maven2")
    testLogging.exceptionFormat = org.gradle.api.tasks.testing.logging.TestExceptionFormat.FULL
}
