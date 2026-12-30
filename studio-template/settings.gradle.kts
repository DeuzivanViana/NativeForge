pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
        // Termux's terminal, which console programs run in.
        exclusiveContent {
            forRepository { maven("https://jitpack.io") }
            filter { includeGroupByRegex("com\\.github\\.termux.*") }
        }
    }
}

rootProject.name = "@PROJECT_NAME@"

include(":app")
include(":runtime:core", ":runtime:metrics", ":runtime:runner", ":runtime:terminal")
