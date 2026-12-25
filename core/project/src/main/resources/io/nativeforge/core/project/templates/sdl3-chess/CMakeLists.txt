# Nightfile. Each folder of src/ is a library that links only the ones it may use, and a test checks that its
# files include no other (see tests/layering_test.cpp and docs/ARCHITECTURE.md).
#
# Builds in NativeForge and on desktop Linux, macOS and Windows:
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

# nightfile_layer(<name> [<library>...]): the sources of src/<name>, allowed to use the given libraries.
function(nightfile_layer name)
    file(GLOB sources CONFIGURE_DEPENDS src/${name}/*.cpp)
    add_library(nightfile_${name} STATIC ${sources})
    target_include_directories(nightfile_${name} PUBLIC src)
    target_link_libraries(nightfile_${name} PUBLIC ${ARGN})
    target_compile_options(nightfile_${name} PRIVATE -Wall -Wextra)
endfunction()

find_package(Threads REQUIRED)

nightfile_layer(chess)
nightfile_layer(game nightfile_chess)
nightfile_layer(engine nightfile_game Threads::Threads)
nightfile_layer(ui nightfile_game)
if(NATIVEFORGE)
    # NativeForge passes the libraries chosen in More › Libraries.
    nightfile_layer(platform nightfile_ui ${NATIVEFORGE_LIBRARIES})
else()
    find_package(SDL3 REQUIRED CONFIG)
    find_package(SDL3_image REQUIRED CONFIG)
    find_package(SDL3_ttf REQUIRED CONFIG)
    nightfile_layer(platform nightfile_ui SDL3_image::SDL3_image SDL3_ttf::SDL3_ttf SDL3::SDL3)
endif()

# The CPU is many times stronger with optimization, also while the rest is built for debugging.
target_compile_options(nightfile_chess PRIVATE -O2)
target_compile_options(nightfile_engine PRIVATE -O2)

# NativeForge runs the target named "main".
if(NATIVEFORGE OR ANDROID)
    # On Android, graphical programs are shared libraries loaded by an activity.
    add_library(main SHARED src/main.cpp)
else()
    add_executable(main src/main.cpp)
endif()
target_link_libraries(main PRIVATE nightfile_engine nightfile_platform)

# Everything but SDL, checked in the terminal: "Run tests (CTest)" in NativeForge.
enable_testing()
file(GLOB test_sources CONFIGURE_DEPENDS tests/*.cpp)
add_executable(nightfile_tests ${test_sources})
target_include_directories(nightfile_tests PRIVATE tests)
target_compile_definitions(nightfile_tests PRIVATE NIGHTFILE_SOURCES="${CMAKE_SOURCE_DIR}/src")
target_link_libraries(nightfile_tests PRIVATE nightfile_engine nightfile_ui)
add_test(NAME nightfile_tests COMMAND nightfile_tests)
