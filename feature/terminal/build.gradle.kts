plugins {
    alias(libs.plugins.nativeforge.android.library)
}

android {
    namespace = "io.nativeforge.feature.terminal"
    ndkVersion = libs.versions.ndk.get()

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

// No Compose here: the console ships inside every exported app (runtime-template).
dependencies {
    api(libs.termux.terminal.view)
    api(libs.termux.terminal.emulator)
    implementation(projects.feature.metrics)
    testImplementation(libs.junit)
    testImplementation(libs.kotlin.test)
}
