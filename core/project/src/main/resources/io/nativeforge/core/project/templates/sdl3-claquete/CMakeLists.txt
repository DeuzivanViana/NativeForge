# Claquete. Each folder of src/ is a library that links only the ones it may use, and a test checks that its files include
# no other (see tests/layering_test.cpp and docs/ARCHITECTURE.md).
#
# Builds in NativeForge and on desktop Linux, where the programs ffmpeg and ffprobe do the work of Android's codecs:
#   cmake -S . -B build && cmake --build build && ctest --test-dir build
cmake_minimum_required(VERSION 3.22...4.2)
project(@PROJECT_NAME@ LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# No C++20 modules here: looking for them would run another tool on every file.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Threads REQUIRED)
if(NATIVEFORGE)
    # NativeForge passes the libraries chosen in More › Libraries.
    add_library(claquete_libraries INTERFACE)
    target_link_libraries(claquete_libraries INTERFACE ${NATIVEFORGE_LIBRARIES})
    set(JSON claquete_libraries)
    set(SCREEN claquete_libraries)
else()
    find_package(nlohmann_json REQUIRED CONFIG)
    find_package(SDL3 REQUIRED CONFIG)
    find_package(SDL3_ttf REQUIRED CONFIG)
    find_package(SDL3_image REQUIRED CONFIG)
    set(JSON nlohmann_json::nlohmann_json)
    set(SCREEN SDL3_image::SDL3_image SDL3_ttf::SDL3_ttf SDL3::SDL3)
endif()

# claquete_layer(<name> [<library>...]): the sources of src/<name>, allowed to use the given libraries.
function(claquete_layer name)
    file(GLOB sources CONFIGURE_DEPENDS src/${name}/*.cpp)
    add_library(claquete_${name} STATIC ${sources})
    target_include_directories(claquete_${name} PUBLIC src)
    target_link_libraries(claquete_${name} PUBLIC ${ARGN})
    # Optimized in debug builds too: mixing sound and drawing text cannot wait.
    target_compile_options(claquete_${name} PRIVATE -Wall -Wextra -O2)
endfunction()

claquete_layer(base Threads::Threads)
claquete_layer(timeline claquete_base)
claquete_layer(edit claquete_timeline)
claquete_layer(captions claquete_edit)
claquete_layer(media claquete_timeline)
claquete_layer(audio claquete_media)
claquete_layer(render claquete_captions claquete_media)
claquete_layer(storage claquete_timeline ${JSON})
claquete_layer(engine claquete_audio claquete_render)
claquete_layer(studio claquete_engine claquete_storage)
claquete_layer(ui claquete_studio)
if(NATIVEFORGE OR ANDROID)
    claquete_layer(gl claquete_render GLESv3)
    claquete_layer(platform claquete_ui claquete_gl ${SCREEN} EGL mediandk android log)
else()
    claquete_layer(gl claquete_render GLESv2)
    claquete_layer(platform claquete_ui claquete_gl ${SCREEN} EGL)
endif()

# NativeForge runs the target named "main".
if(NATIVEFORGE OR ANDROID)
    # On Android, graphical programs are shared libraries loaded by an activity.
    add_library(main SHARED src/main.cpp)
else()
    add_executable(main src/main.cpp)
endif()
target_link_libraries(main PRIVATE claquete_platform)

# Everything but the drawing itself and the codecs, checked in the terminal: "Run tests (CTest)" in NativeForge.
enable_testing()
file(GLOB test_sources CONFIGURE_DEPENDS tests/*.cpp)
add_executable(claquete_tests ${test_sources})
target_include_directories(claquete_tests PRIVATE tests)
target_compile_definitions(claquete_tests PRIVATE CLAQUETE_SOURCES="${CMAKE_SOURCE_DIR}/src")
target_link_libraries(claquete_tests PRIVATE claquete_ui)
add_test(NAME claquete_tests COMMAND claquete_tests)
