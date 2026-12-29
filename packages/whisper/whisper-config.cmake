# find_package(whisper), then link `whisper`.
if(NOT TARGET whisper)
    get_filename_component(_whisper_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
    add_library(whisper STATIC IMPORTED)
    set_target_properties(whisper PROPERTIES
        IMPORTED_LOCATION "${_whisper_prefix}/lib/libwhisper.a"
        INTERFACE_INCLUDE_DIRECTORIES "${_whisper_prefix}/include"
        INTERFACE_LINK_LIBRARIES "log;dl;m")
    unset(_whisper_prefix)
endif()
