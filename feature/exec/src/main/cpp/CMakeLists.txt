cmake_minimum_required(VERSION 3.22.1)
project(nativeforge_exec C CXX)

# Preloaded into the tools and programs the IDE starts when Android refuses to execute them
# directly (see nf_exec.c). Never loaded into the IDE itself or into exported apps.
add_library(nativeforge_exec SHARED nf_exec.c)
target_compile_options(nativeforge_exec PRIVATE -Wall -Wextra -Werror -fvisibility=hidden -fno-builtin -U_FORTIFY_SOURCE
    # Programs do pass a NULL argv, whatever the libc headers promise: keep the checks for it.
    -fno-delete-null-pointer-checks)
target_link_libraries(nativeforge_exec PRIVATE dl)
target_link_options(nativeforge_exec PRIVATE "-Wl,-z,max-page-size=16384")

# posix_spawn for Termux's CMake and ccache, in place of the package's library, which is linked for
# 4 KB pages (see SpawnLibrary in core/toolchain). The sources are unchanged copies from
# packages/libandroid-spawn (version 0.3) of github.com/termux/termux-packages.
add_library(android-spawn SHARED android-spawn/posix_spawn.cpp)
target_compile_options(android-spawn PRIVATE -Os -fno-exceptions -fno-rtti)
target_link_options(android-spawn PRIVATE "-Wl,-z,max-page-size=16384")
