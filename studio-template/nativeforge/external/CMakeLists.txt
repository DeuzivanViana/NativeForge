# Written by NativeForge. The project is built by Make, Ninja or Meson, which Gradle cannot run by
# itself: this wraps the build (run.cmake) in a target that Gradle knows, and that target's file is
# replaced with the program the build made.
cmake_minimum_required(VERSION 3.22)
project(program C CXX)

if(CMAKE_HOST_WIN32 AND NOT NF_BUILD_SYSTEM STREQUAL "MESON")
  message(FATAL_ERROR "Makefiles and build.ninja files need a Unix shell: build this project on Linux, macOS or in WSL.")
endif()

set(work "${CMAKE_BINARY_DIR}/external")
set(program "${work}/program")

if(ANDROID_ABI STREQUAL "arm64-v8a")
  set(cpu aarch64)
elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
  set(cpu arm)
else()
  set(cpu x86_64)
endif()

# Everything run.cmake needs, since it runs outside of this file.
set(settings "")
foreach(name
    NF_PROJECT_DIR NF_BUILD_SYSTEM NF_BUILD_TARGET NF_BUILD_ARGUMENTS NF_PROGRAM_FILE NF_RUN_TARGET NF_MESON_OPTIONS NF_meson_ROOT
    NF_COMPILE_FLAGS NF_LINK_FLAGS NF_LINK_LIBRARIES NF_LIBRARY_DIRS NF_RUNTIME_LIBRARIES
    NATIVEFORGE_RUNTIME NATIVEFORGE_INCLUDE_DIRS CMAKE_BUILD_TYPE CMAKE_MAKE_PROGRAM
    ANDROID_NDK ANDROID_HOST_TAG ANDROID_TOOLCHAIN_ROOT CMAKE_C_COMPILER CMAKE_CXX_COMPILER CMAKE_C_COMPILER_TARGET
    CMAKE_HOST_WIN32 work program cpu)
  string(APPEND settings "set(${name} [==[${${name}}]==])\n")
endforeach()
file(CONFIGURE OUTPUT "${work}/settings.cmake" CONTENT "${settings}" @ONLY)

# The project's own tool decides what is out of date, so it runs in every build.
add_custom_target(external
  COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_LIST_DIR}/run.cmake" "${work}/settings.cmake"
  BYPRODUCTS "${program}" USES_TERMINAL VERBATIM)

file(CONFIGURE OUTPUT "${work}/placeholder.c" CONTENT "int main(void) { return 0; }\n" @ONLY)
if(NATIVEFORGE_RUNTIME STREQUAL "CONSOLE")
  add_executable(main "${work}/placeholder.c")
else()
  add_library(main SHARED "${work}/placeholder.c")
endif()
add_dependencies(main external)
set_target_properties(main PROPERTIES LINK_DEPENDS "${program}")
add_custom_command(TARGET main POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy "${program}" "$<TARGET_FILE:main>" VERBATIM)
