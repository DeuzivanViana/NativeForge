plugins {
    id("com.android.library")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "io.nativeforge.feature.runner"
    compileSdk = @COMPILE_SDK@
    ndkVersion = "@NDK_VERSION@"

    defaultConfig {
        minSdk = @MIN_SDK@
        consumerProguardFiles("consumer-rules.pro")
        externalNativeBuild.cmake {
            arguments += "-DANDROID_STL=none"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    externalNativeBuild.cmake {
        path = file("src/main/cpp/CMakeLists.txt")
        version = "@CMAKE_VERSION@"
    }
}

kotlin {
    compilerOptions.jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
}

dependencies {
    api(project(":runtime:core"))
    implementation(project(":runtime:metrics"))
    implementation("androidx.core:core-ktx:@CORE_KTX_VERSION@")
}
