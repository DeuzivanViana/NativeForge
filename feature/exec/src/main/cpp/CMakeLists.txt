cmake_minimum_required(VERSION 3.22.1)
project(nativeforge_exec C)

# Preloaded into the tools and programs the IDE starts when Android refuses to execute them
# directly (see nf_exec.c). Never loaded into the IDE itself or into exported apps.
add_library(nativeforge_exec SHARED nf_exec.c)
target_compile_options(nativeforge_exec PRIVATE -Wall -Wextra -Werror -fvisibility=hidden -fno-builtin -U_FORTIFY_SOURCE
    # Programs do pass a NULL argv, whatever the libc headers promise: keep the checks for it.
    -fno-delete-null-pointer-checks)
target_link_libraries(nativeforge_exec PRIVATE dl)
target_link_options(nativeforge_exec PRIVATE "-Wl,-z,max-page-size=16384")
