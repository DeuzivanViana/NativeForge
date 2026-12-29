# FreeCut. Each folder of src/ is a library that links only the ones it may use, and a test checks that its files include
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
    add_library(freecut_libraries INTERFACE)
    target_link_libraries(freecut_libraries INTERFACE ${NATIVEFORGE_LIBRARIES})
    set(WHISPER freecut_libraries)
    set(JSON freecut_libraries)
    set(SCREEN freecut_libraries)
else()
    find_package(nlohmann_json REQUIRED CONFIG)
    find_package(SDL3 REQUIRED CONFIG)
    find_package(SDL3_ttf REQUIRED CONFIG)
    find_package(SDL3_image REQUIRED CONFIG)
    find_package(whisper QUIET CONFIG)
    set(WHISPER whisper)
    set(JSON nlohmann_json::nlohmann_json)
    set(SCREEN SDL3_image::SDL3_image SDL3_ttf::SDL3_ttf SDL3::SDL3)
endif()

# freecut_layer(<name> [<library>...]): the sources of src/<name>, allowed to use the given libraries.
function(freecut_layer name)
    file(GLOB sources CONFIGURE_DEPENDS src/${name}/*.cpp)
    add_library(freecut_${name} STATIC ${sources})
    target_include_directories(freecut_${name} PUBLIC src)
    target_link_libraries(freecut_${name} PUBLIC ${ARGN})
    # Optimized in debug builds too: mixing sound and drawing text cannot wait.
    target_compile_options(freecut_${name} PRIVATE -Wall -Wextra -O2)
endfunction()

freecut_layer(base Threads::Threads)
freecut_layer(timeline freecut_base)
freecut_layer(edit freecut_timeline)
freecut_layer(captions freecut_edit)
freecut_layer(media freecut_timeline)
freecut_layer(audio freecut_media)
freecut_layer(render freecut_captions freecut_media)
freecut_layer(storage freecut_timeline ${JSON})
freecut_layer(engine freecut_audio freecut_render)
freecut_layer(studio freecut_engine freecut_storage)
freecut_layer(ui freecut_studio)
# Captions written from what is said. Without whisper.cpp everything else works the same.
if(whisper_FOUND OR "whisper" IN_LIST NATIVEFORGE_LIBRARIES)
    freecut_layer(speech freecut_captions ${WHISPER})
endif()
if(NATIVEFORGE OR ANDROID)
    freecut_layer(gl freecut_render GLESv3)
    freecut_layer(platform freecut_ui freecut_gl ${SCREEN} EGL mediandk android log)
else()
    freecut_layer(gl freecut_render GLESv2)
    freecut_layer(platform freecut_ui freecut_gl ${SCREEN} EGL)
endif()

# NativeForge runs the target named "main".
if(NATIVEFORGE OR ANDROID)
    # On Android, graphical programs are shared libraries loaded by an activity.
    add_library(main SHARED src/main.cpp)
else()
    add_executable(main src/main.cpp)
endif()
target_link_libraries(main PRIVATE freecut_platform)
if(TARGET freecut_speech)
    target_link_libraries(main PRIVATE freecut_speech)
    target_compile_definitions(main PRIVATE FREECUT_SPEECH)
endif()

# Everything but the drawing itself and the codecs, checked in the terminal: "Run tests (CTest)" in NativeForge.
enable_testing()
file(GLOB test_sources CONFIGURE_DEPENDS tests/*.cpp)
add_executable(freecut_tests ${test_sources})
target_include_directories(freecut_tests PRIVATE tests)
target_compile_definitions(freecut_tests PRIVATE FREECUT_SOURCES="${CMAKE_SOURCE_DIR}/src")
target_link_libraries(freecut_tests PRIVATE freecut_ui)
add_test(NAME freecut_tests COMMAND freecut_tests)
