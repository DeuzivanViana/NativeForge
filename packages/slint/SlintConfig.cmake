# find_package(Slint) for NativeForge's "slint" package (Android). Installed as
# lib/cmake/Slint/SlintConfig.cmake by packages/build-android-libs.sh.
#
#   find_package(Slint REQUIRED)
#   add_library(main SHARED src/main.cpp)
#   slint_target_sources(main src/app.slint)   # writes app.h, compiled on the phone
#   target_link_libraries(main PRIVATE Slint::Slint)
#
# The runtime has the software renderer and no windowing backend: include
# <slint_nativeforge.h> and call slint_nativeforge::init() to draw on NativeForge's SDL3 host.
get_filename_component(_SLINT_PREFIX "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)

if(NOT TARGET Slint::Slint)
    add_library(Slint::slint_cpp SHARED IMPORTED)
    set_target_properties(Slint::slint_cpp PROPERTIES
        IMPORTED_LOCATION "${_SLINT_PREFIX}/lib/libslint_cpp.so"
        IMPORTED_SONAME "libslint_cpp.so")

    add_library(Slint::Slint INTERFACE IMPORTED)
    set_target_properties(Slint::Slint PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${_SLINT_PREFIX}/include/slint"
        INTERFACE_LINK_LIBRARIES Slint::slint_cpp
        INTERFACE_COMPILE_FEATURES cxx_std_20
        SLINT_ENABLED_FEATURES "RENDERER_SOFTWARE;STD")

    add_executable(Slint::slint-compiler IMPORTED GLOBAL)
    set_target_properties(Slint::slint-compiler PROPERTIES
        IMPORTED_LOCATION "${_SLINT_PREFIX}/bin/slint-compiler")
endif()

# Images and fonts go inside the program, so exported APKs need no files next to it.
set(DEFAULT_SLINT_EMBED_RESOURCES "embed-files" CACHE STRING
    "The default resource embedding option to pass to the Slint compiler")
set(SLINT_STYLE "material" CACHE STRING "The Slint widget style")
set_property(GLOBAL PROPERTY SLINT_STYLE ${SLINT_STYLE})

include("${CMAKE_CURRENT_LIST_DIR}/SlintMacro.cmake")
unset(_SLINT_PREFIX)
