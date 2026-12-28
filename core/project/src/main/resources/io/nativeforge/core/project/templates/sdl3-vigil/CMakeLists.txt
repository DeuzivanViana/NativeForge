# Vigil. Each folder of src/ is a library that links only the ones it may use, and a test checks that its files include no
# other (see tests/layering_test.cpp and docs/ARCHITECTURE.md). What the ESP32 runs too is in firmware/vigil_esp32/src/shared.
#
# Builds in NativeForge and on desktop Linux and macOS, where a drawn scene takes the place of the camera:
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

set(SHARED_CODE ${CMAKE_SOURCE_DIR}/firmware/vigil_esp32/src/shared)
find_package(Threads REQUIRED)

if(NATIVEFORGE)
    # NativeForge passes the libraries chosen in More › Libraries.
    add_library(vigil_libraries INTERFACE)
    target_link_libraries(vigil_libraries INTERFACE ${NATIVEFORGE_LIBRARIES})
    set(CRYPTO vigil_libraries)
    set(PICTURES vigil_libraries)
    set(SCREEN vigil_libraries)
else()
    find_package(SDL3 REQUIRED CONFIG)
    find_package(SDL3_ttf REQUIRED CONFIG)
    find_package(MbedTLS 3 REQUIRED CONFIG)
    find_path(STB_INCLUDE_DIR stb_image_write.h PATH_SUFFIXES stb REQUIRED)
    add_library(vigil_pictures INTERFACE)
    target_include_directories(vigil_pictures INTERFACE ${STB_INCLUDE_DIR})
    set(CRYPTO MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto)
    set(PICTURES vigil_pictures)
    set(SCREEN SDL3_ttf::SDL3_ttf SDL3::SDL3)
endif()

# vigil_layer(<name> <folder> [<library>...]): the sources of a folder, allowed to use the given libraries.
function(vigil_layer name folder)
    file(GLOB sources CONFIGURE_DEPENDS ${folder}/*.cpp)
    add_library(vigil_${name} STATIC ${sources})
    target_include_directories(vigil_${name} PUBLIC src ${SHARED_CODE})
    target_link_libraries(vigil_${name} PUBLIC ${ARGN})
    # Optimized while the rest is built for debugging too: pictures and encryption are most of the work.
    target_compile_options(vigil_${name} PRIVATE -Wall -Wextra -O2 -fstack-protector-strong)
endfunction()

vigil_layer(vision ${SHARED_CODE}/vision)
vigil_layer(link ${SHARED_CODE}/link vigil_vision ${CRYPTO})
vigil_layer(security src/security vigil_link)
vigil_layer(media src/media vigil_link ${PICTURES})
vigil_layer(storage src/storage vigil_security vigil_media)
vigil_layer(net src/net vigil_security)
vigil_layer(watch src/watch vigil_storage vigil_net Threads::Threads)
vigil_layer(panel src/panel vigil_watch)
vigil_layer(station src/station vigil_panel)
vigil_layer(ui src/ui vigil_station)
vigil_layer(platform src/platform vigil_ui ${SCREEN})
if(NATIVEFORGE OR ANDROID)
    target_link_libraries(vigil_platform PUBLIC camera2ndk mediandk android log dl)
endif()

# The files of web/ become part of the program.
file(GLOB_RECURSE web_files CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/web/*)
set(web_source ${CMAKE_BINARY_DIR}/web_files.cpp)
add_custom_command(OUTPUT ${web_source}
    COMMAND ${CMAKE_COMMAND} -DWEB=${CMAKE_SOURCE_DIR}/web -DOUTPUT=${web_source} -P ${CMAKE_SOURCE_DIR}/cmake/embed_web.cmake
    DEPENDS ${web_files} ${CMAKE_SOURCE_DIR}/cmake/embed_web.cmake
    COMMENT "Putting the web panel into the program")
target_sources(vigil_panel PRIVATE ${web_source})

# NativeForge runs the target named "main".
if(NATIVEFORGE OR ANDROID)
    # On Android, graphical programs are shared libraries loaded by an activity.
    add_library(main SHARED src/main.cpp)
else()
    add_executable(main src/main.cpp)
endif()
target_link_libraries(main PRIVATE vigil_platform)

# Everything but the screen and the camera, checked in the terminal: "Run tests (CTest)" in NativeForge.
enable_testing()
file(GLOB test_sources CONFIGURE_DEPENDS tests/*.cpp)
add_executable(vigil_tests ${test_sources})
target_include_directories(vigil_tests PRIVATE tests)
target_compile_definitions(vigil_tests PRIVATE VIGIL_SOURCES="${CMAKE_SOURCE_DIR}")
target_link_libraries(vigil_tests PRIVATE vigil_station)
add_test(NAME vigil_tests COMMAND vigil_tests)
