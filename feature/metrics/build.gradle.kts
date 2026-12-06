plugins {
    alias(libs.plugins.nativeforge.android.library)
}

android {
    namespace = "io.nativeforge.feature.metrics"
}

// Plain Views, no Compose: the runner and the console use it, and both ship in exported apps.
dependencies {
    api(projects.core.common)
}
