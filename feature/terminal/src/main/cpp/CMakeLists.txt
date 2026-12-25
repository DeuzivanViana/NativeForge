cmake_minimum_required(VERSION 3.22.1)
project(termux C)

# The native half of Termux's terminal-emulator library, built here because the published one is
# linked for 4 KB memory pages, which Google Play refuses. termux.c is an unchanged copy of
# terminal-emulator/src/main/jni/termux.c (Apache-2.0) at the tag of `termux` in
# gradle/libs.versions.toml: update both together. The name must stay libtermux.so, which
# com.termux.terminal.JNI loads (see pickFirsts in AndroidApplicationConventionPlugin).
add_library(termux SHARED termux.c)
target_compile_options(termux PRIVATE -std=c11 -Wall -Wextra -Werror -Os)
target_link_options(termux PRIVATE "-Wl,--gc-sections" "-Wl,-z,max-page-size=16384")
