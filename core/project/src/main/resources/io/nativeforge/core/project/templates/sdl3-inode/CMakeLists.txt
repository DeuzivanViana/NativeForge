# Inode. Each folder of src/ is a library that links only the ones it may use, and a test checks that its files
# include no other (see tests/layering_test.cpp and docs/ARCHITECTURE.md).
#
# Builds in NativeForge and on desktop Linux and macOS:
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

# inode_layer(<name> [<library>...]): the sources of src/<name>, allowed to use the given libraries.
function(inode_layer name)
    file(GLOB sources CONFIGURE_DEPENDS src/${name}/*.cpp)
    add_library(inode_${name} STATIC ${sources})
    target_include_directories(inode_${name} PUBLIC src)
    target_link_libraries(inode_${name} PUBLIC ${ARGN})
    target_compile_options(inode_${name} PRIVATE -Wall -Wextra)
endfunction()

find_package(Threads REQUIRED)

inode_layer(base Threads::Threads)
inode_layer(codec inode_base)
inode_layer(files inode_codec)
inode_layer(archive inode_files)
inode_layer(browser inode_archive)
inode_layer(ui inode_browser)
inode_layer(viewers inode_ui)
inode_layer(actions inode_ui)
if(NATIVEFORGE)
    # NativeForge passes the libraries chosen in More › Libraries.
    inode_layer(platform inode_ui ${NATIVEFORGE_LIBRARIES})
else()
    # A computer has no android-bridge: platform/desktop_phone.cpp stands in for the phone.
    find_package(SDL3 REQUIRED CONFIG)
    find_package(SDL3_image REQUIRED CONFIG)
    find_package(SDL3_ttf REQUIRED CONFIG)
    inode_layer(platform inode_ui SDL3_image::SDL3_image SDL3_ttf::SDL3_ttf SDL3::SDL3)
endif()

# Compression and checksums are many times faster with optimization, also while the rest is built for debugging.
target_compile_options(inode_codec PRIVATE -O2)

# NativeForge runs the target named "main".
if(NATIVEFORGE OR ANDROID)
    # On Android, graphical programs are shared libraries loaded by an activity.
    add_library(main SHARED src/main.cpp)
else()
    add_executable(main src/main.cpp)
endif()
target_link_libraries(main PRIVATE inode_actions inode_viewers inode_platform)

# Everything but SDL, checked in the terminal: "Run tests (CTest)" in NativeForge.
enable_testing()
file(GLOB test_sources CONFIGURE_DEPENDS tests/*.cpp)
add_executable(inode_tests ${test_sources})
target_include_directories(inode_tests PRIVATE tests)
target_compile_definitions(inode_tests PRIVATE INODE_SOURCES="${CMAKE_SOURCE_DIR}/src")
target_link_libraries(inode_tests PRIVATE inode_actions inode_viewers)
add_test(NAME inode_tests COMMAND inode_tests)
