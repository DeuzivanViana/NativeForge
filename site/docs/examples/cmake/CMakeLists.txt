cmake_minimum_required(VERSION 3.22...4.2)
project(cmake_game LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The rules of the game, without graphics, so tests can use them too.
add_library(game STATIC src/score.cpp)
target_include_directories(game PUBLIC src)

if(NATIVEFORGE OR ANDROID)
    add_library(main SHARED src/main.cpp)   # graphical programs are shared libraries on Android
else()
    add_executable(main src/main.cpp)
endif()
target_link_libraries(main PRIVATE game)

if(NATIVEFORGE)
    target_link_libraries(main PRIVATE ${NATIVEFORGE_LIBRARIES})   # the project's packages
else()
    find_package(raylib REQUIRED)                                  # the same library on a computer
    target_link_libraries(main PRIVATE raylib)
endif()
