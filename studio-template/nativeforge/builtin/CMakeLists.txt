# Written by NativeForge. The project has no build script: like NativeForge's built-in build, this
# compiles every C, C++ and assembly file under the source folder into one program. New files are
# picked up by themselves.
cmake_minimum_required(VERSION 3.22.1)
project(program C CXX ASM)

# nativeforge.cmake already gave the optimization flags, before the project's own.
foreach(language C CXX ASM)
  set(CMAKE_${language}_FLAGS_DEBUG "")
  set(CMAKE_${language}_FLAGS_RELEASE "")
endforeach()

# Files below hidden folders and folders of generated files are not sources.
function(nf_sources result)
  set(patterns "")
  foreach(extension IN LISTS ARGN)
    list(APPEND patterns "${NF_SOURCE_DIR}/*.${extension}")
  endforeach()
  file(GLOB_RECURSE files RELATIVE "${NF_SOURCE_DIR}" CONFIGURE_DEPENDS ${patterns})
  list(FILTER files EXCLUDE REGEX "(^|/)(\\.[^/]*|build|CMakeFiles|node_modules|out)/")
  list(TRANSFORM files PREPEND "${NF_SOURCE_DIR}/")
  set(${result} "${files}" PARENT_SCOPE)
endfunction()

nf_sources(sources c cpp cc cxx c++ s S)
nf_sources(slint_files slint)
if(NOT sources AND NOT slint_files)
  message(FATAL_ERROR "No C/C++ source files found in ${NF_SOURCE_DIR}")
endif()

if(NATIVEFORGE_RUNTIME STREQUAL "CONSOLE")
  add_executable(main ${sources})
else()
  add_library(main SHARED ${sources})
endif()
target_compile_options(main PRIVATE
  "$<$<COMPILE_LANGUAGE:C,ASM>:-std=${NF_C_STANDARD}>"
  "$<$<COMPILE_LANGUAGE:CXX>:-std=${NF_CXX_STANDARD}>")
if(NF_LANGUAGE STREQUAL "CPP")
  set_target_properties(main PROPERTIES LINKER_LANGUAGE CXX)
endif()
if(NF_PRECOMPILED_HEADER)
  target_precompile_headers(main PRIVATE "${NF_PRECOMPILED_HEADER}")
endif()

# .slint files become C++ headers, written by the Slint compiler for this computer.
if(slint_files AND NF_SLINT_COMPILER)
  set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
  file(MAKE_DIRECTORY "${generated}")
  set(headers "")
  foreach(input IN LISTS slint_files)
    get_filename_component(name "${input}" NAME_WE)
    set(output "${generated}/${name}.h")
    set(arguments "")
    foreach(argument IN LISTS NF_SLINT_ARGUMENTS)
      string(REPLACE "{input}" "${input}" argument "${argument}")
      string(REPLACE "{output}" "${output}" argument "${argument}")
      string(REPLACE "{depfile}" "${output}.d" argument "${argument}")
      list(APPEND arguments "${argument}")
    endforeach()
    add_custom_command(OUTPUT "${output}" COMMAND "${NF_SLINT_COMPILER}" ${arguments}
      DEPENDS "${input}" DEPFILE "${output}.d" VERBATIM)
    list(APPEND headers "${output}")
  endforeach()
  target_sources(main PRIVATE ${headers})
  target_include_directories(main PRIVATE "${generated}")
endif()
