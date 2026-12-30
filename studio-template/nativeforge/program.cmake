# Written by NativeForge. Names the project's program libnf_program.so, the file that the app
# starts (app/src/main/assets/nativeforge/launch.json), and puts it and the shared libraries it
# loads where Gradle packs them from.
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR OR NF_PROGRAM_DEFERRED)
  return()
endif()
set(NF_PROGRAM_DEFERRED TRUE)

cmake_policy(PUSH)
cmake_policy(VERSION 3.22)

function(nf_collect_programs result directory type)
  set(programs "")
  get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  foreach(target IN LISTS targets)
    get_target_property(kind ${target} TYPE)
    if(kind STREQUAL type)
      list(APPEND programs ${target})
    endif()
  endforeach()
  get_property(children DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(child IN LISTS children)
    nf_collect_programs(found "${child}" ${type})
    list(APPEND programs ${found})
  endforeach()
  set(${result} "${programs}" PARENT_SCOPE)
endfunction()

function(nf_prepare_program)
  if(NATIVEFORGE_RUNTIME STREQUAL "CONSOLE")
    set(type EXECUTABLE)
    set(description "an executable")
  else()
    set(type SHARED_LIBRARY)
    set(description "a shared library")
  endif()
  nf_collect_programs(programs "${CMAKE_SOURCE_DIR}" ${type})
  set(target "${NF_PROGRAM_TARGET}")
  if(NOT target)
    list(LENGTH programs count)
    if(NOT count EQUAL 1)
      message(FATAL_ERROR "Which program should the app start? Set NF_TARGET in nativeforge/project.cmake to one of: ${programs}")
    endif()
    set(target ${programs})
  elseif(NOT target IN_LIST programs)
    message(FATAL_ERROR "The app needs the target '${target}' to be ${description}. Targets of that kind: ${programs}")
  endif()

  set_target_properties(${target} PROPERTIES
    PREFIX "lib" OUTPUT_NAME nf_program SUFFIX ".so" DEBUG_POSTFIX "" RELEASE_POSTFIX ""
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
  if(NF_RUNTIME_LIBRARIES)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${NF_RUNTIME_LIBRARIES} "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}" VERBATIM)
  endif()
endfunction()

cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL nf_prepare_program)

cmake_policy(POP)
