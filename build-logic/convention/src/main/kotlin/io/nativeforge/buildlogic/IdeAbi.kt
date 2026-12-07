package io.nativeforge.buildlogic

/**
 * The CPU architectures the IDE is built for. Each one is a product flavor of `:app`
 * (dimension [DIMENSION]) and gives its own APK, with only that architecture's native
 * libraries and bundled packages: one APK with all three would be about twice as large.
 *
 * Releases publish [ARM64] (nearly every current phone) and [ARM] (older 32-bit phones);
 * [X86_64] is for the emulator (CI smoke tests and benchmarks).
 */
enum class IdeAbi(
    /** Product flavor name; Gradle tasks are `assemble<Flavor>Release`. */
    val flavorName: String,
    /** Android ABI name, as in `lib/<abi>/` and `Build.SUPPORTED_ABIS`. */
    val androidAbi: String,
    /** Directory of this architecture in `app/bundled-packages/` (Termux/Debian name). */
    val packagesArch: String,
) {
    ARM64("arm64", "arm64-v8a", "aarch64"),
    ARM("arm", "armeabi-v7a", "arm"),
    X86_64("x86_64", "x86_64", "x86_64"),
    ;

    companion object {
        const val DIMENSION = "abi"

        /** Flavor that Android Studio selects first. */
        val DEFAULT = ARM64

        fun forFlavor(name: String?): IdeAbi =
            values().firstOrNull { it.flavorName == name } ?: error("No ABI flavor named $name")
    }
}
