plugins {
    alias(libs.plugins.nativeforge.jvm.library)
}

// Use cases: the app's operations that combine several core modules (packages, build, export).
// The modules they combine stay independent of each other; screens and the remote server call these.
dependencies {
    api(projects.core.common)
    api(projects.core.project)
    api(projects.core.toolchain)
    api(projects.core.build)
    api(projects.core.packages)
    api(projects.core.export)
}
