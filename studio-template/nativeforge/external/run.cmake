# Written by NativeForge. Builds a copy of the project for one architecture with its own tool
# (cmake -P run.cmake <settings.cmake>) and leaves the program it made in ${program}.
cmake_minimum_required(VERSION 3.22)
include("${CMAKE_ARGV3}")

if(NATIVEFORGE_RUNTIME STREQUAL "CONSOLE")
  set(shared FALSE)
else()
  set(shared TRUE)
endif()

# Runs the tool; its errors stay on the screen, where Android Studio shows them.
function(nf_run directory)
  execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${directory}" RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    list(GET ARGN 0 tool)
    get_filename_component(tool "${tool}" NAME)
    message(FATAL_ERROR "${tool} failed (${result}): its errors are above.")
  endif()
endfunction()

cmake_host_system_information(RESULT jobs QUERY NUMBER_OF_LOGICAL_CORES)

if(NF_BUILD_SYSTEM STREQUAL "MESON")
  set(build "${work}/meson")
  find_program(python NAMES python3 python py REQUIRED)

  # [a b "c d"] of flags, which CMake keeps as one line with quoted paths, as a Meson array.
  function(nf_meson_array result flags)
    separate_arguments(words UNIX_COMMAND "${flags}")
    set(quoted "")
    foreach(word IN LISTS words ARGN)
      string(REPLACE "\\" "\\\\" word "${word}")
      string(REPLACE "'" "\\'" word "${word}")
      list(APPEND quoted "'${word}'")
    endforeach()
    list(JOIN quoted ", " quoted)
    set(${result} "[${quoted}]" PARENT_SCOPE)
  endfunction()

  # A project whose meson.build asks for the entry point gives it to its program alone.
  set(entry "")
  file(READ "${NF_PROJECT_DIR}/meson.build" script)
  if(script MATCHES "nativeforge_entry_link_args" AND NATIVEFORGE_RUNTIME STREQUAL "NATIVE_ACTIVITY")
    set(entry -Wl,-u,ANativeActivity_onCreate)
    string(REPLACE "${entry}" "" NF_LINK_FLAGS "${NF_LINK_FLAGS}")
  endif()
  nf_meson_array(c "" "${CMAKE_C_COMPILER}" "--target=${CMAKE_C_COMPILER_TARGET}")
  nf_meson_array(cpp "" "${CMAKE_CXX_COMPILER}" "--target=${CMAKE_C_COMPILER_TARGET}")
  nf_meson_array(ar "" "${ANDROID_TOOLCHAIN_ROOT}/bin/llvm-ar")
  nf_meson_array(strip "" "${ANDROID_TOOLCHAIN_ROOT}/bin/llvm-strip")
  nf_meson_array(entry "${entry}")
  nf_meson_array(compile "${NF_COMPILE_FLAGS}")
  nf_meson_array(link "${NF_LINK_FLAGS} ${NF_LINK_LIBRARIES}")
  file(CONFIGURE OUTPUT "${work}/cross.ini" CONTENT "[binaries]
c = ${c}
cpp = ${cpp}
ar = ${ar}
strip = ${strip}

[host_machine]
system = 'android'
cpu_family = '${cpu}'
cpu = '${cpu}'
endian = 'little'

[properties]
nativeforge = true
nativeforge_entry_link_args = ${entry}

[built-in options]
c_args = ${compile}
cpp_args = ${compile}
c_link_args = ${link}
cpp_link_args = ${link}
" @ONLY)
  string(TOLOWER "${CMAKE_BUILD_TYPE}" type)
  list(TRANSFORM NF_MESON_OPTIONS PREPEND "-D")
  set(setup setup --cross-file "${work}/cross.ini" --buildtype=${type} ${NF_MESON_OPTIONS} "${build}" "${NF_PROJECT_DIR}")
  file(SHA256 "${work}/cross.ini" stamp)
  string(APPEND stamp " ${setup}")
  set(previous "")
  if(EXISTS "${work}/setup.txt")
    file(READ "${work}/setup.txt" previous)
  endif()
  set(ENV{NINJA} "${CMAKE_MAKE_PROGRAM}")
  if(NOT previous STREQUAL stamp)
    file(REMOVE_RECURSE "${build}")
    nf_run("${work}" "${python}" "${NF_meson_ROOT}/share/meson/meson.py" ${setup})
    file(WRITE "${work}/setup.txt" "${stamp}")
  endif()
  nf_run("${work}" "${CMAKE_MAKE_PROGRAM}" -C "${build}" ${NF_BUILD_ARGUMENTS} ${NF_BUILD_TARGET})
  set(output "${build}")
else()
  # These build inside the project's folder, where the architectures would overwrite each other:
  # each one gets a copy. Files that left the project leave the copy too.
  set(output "${work}/project")
  file(GLOB_RECURSE files LIST_DIRECTORIES false RELATIVE "${NF_PROJECT_DIR}" "${NF_PROJECT_DIR}/*")
  if(EXISTS "${work}/files.cmake")
    include("${work}/files.cmake")
    list(REMOVE_ITEM copied ${files})
    foreach(file IN LISTS copied)
      file(REMOVE "${output}/${file}")
    endforeach()
  endif()
  file(COPY "${NF_PROJECT_DIR}/" DESTINATION "${output}")
  file(WRITE "${work}/files.cmake" "set(copied [==[${files}]==])\n")

  # gcc, cc, clang... for scripts that name a compiler or overwrite CFLAGS, as in NativeForge.
  set(always "--target=${CMAKE_C_COMPILER_TARGET} -DNATIVEFORGE=1 -DNATIVEFORGE_RUNTIME_${NATIVEFORGE_RUNTIME}=1")
  if(shared)
    string(APPEND always " -fPIC")
    string(APPEND NF_LINK_FLAGS " -shared -Wl,--no-undefined")
  endif()
  foreach(dir IN LISTS NATIVEFORGE_INCLUDE_DIRS)
    string(APPEND always " -I\"${dir}\"")
  endforeach()
  set(renamed "")
  foreach(dir IN LISTS NF_LIBRARY_DIRS)
    file(GLOB libraries "${dir}/lib*.so" "${dir}/lib*.a")
    foreach(library IN LISTS libraries)
      get_filename_component(name "${library}" NAME_WLE)
      string(REGEX REPLACE "^lib" "" name "${name}")
      string(APPEND renamed "    -l${name}) a=\"${library}\" ;;\n")
    endforeach()
  endforeach()
  foreach(name gcc cc clang g++ c++ clang++)
    set(compiler "${CMAKE_C_COMPILER}")
    if(name MATCHES "\\+\\+$")
      set(compiler "${CMAKE_CXX_COMPILER}")
    endif()
    file(WRITE "${work}/bin/${name}.new" "#!/bin/sh
link=1
for a do case \"$a\" in -c|-S|-E|-M|-MM|-fsyntax-only) link=0 ;; esac; done
for a do
  shift
  case \"$a\" in
    -lGL|-lGLEW|-lGLU|-lX11|-lXcursor|-lXext|-lXfixes|-lXi|-lXinerama|-lXrandr|-lXrender|-lXxf86vm|-lasound|-lgdi32|-lglfw|-lglfw3|-lglut|-lkernel32|-lopengl32|-lpthread|-lpulse|-lpulse-simple|-lrt|-luser32|-lwayland-client|-lwayland-cursor|-lwayland-egl|-lwinmm|-lxcb|-lxkbcommon) continue ;;
${renamed}  esac
  set -- \"$@\" \"$a\"
done
if [ $link = 1 ] && [ $# -gt 0 ]; then
  exec \"${compiler}\" ${always} \"$@\" ${NF_LINK_FLAGS} ${NF_LINK_LIBRARIES}
fi
exec \"${compiler}\" ${always} \"$@\"
")
  endforeach()
  foreach(name ar ranlib strip nm objcopy)
    file(WRITE "${work}/bin/${name}.new" "#!/bin/sh\nexec \"${ANDROID_TOOLCHAIN_ROOT}/bin/llvm-${name}\" \"$@\"\n")
  endforeach()
  file(GLOB scripts "${work}/bin/*.new")
  foreach(script IN LISTS scripts)
    string(REGEX REPLACE "\\.new$" "" final "${script}")
    file(COPY_FILE "${script}" "${final}" ONLY_IF_DIFFERENT)
    file(REMOVE "${script}")
    file(CHMOD "${final}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
  endforeach()

  set(ENV{PATH} "${work}/bin:$ENV{PATH}")
  set(ENV{CC} "${work}/bin/cc")
  set(ENV{CXX} "${work}/bin/c++")
  set(ENV{AR} "${work}/bin/ar")
  set(ENV{CFLAGS} "${NF_COMPILE_FLAGS}")
  set(ENV{CXXFLAGS} "${NF_COMPILE_FLAGS}")
  set(ENV{LDFLAGS} "${NF_LINK_FLAGS}")
  set(ENV{LDLIBS} "${NF_LINK_LIBRARIES}")
  set(ENV{NATIVEFORGE} 1)
  set(ENV{NATIVEFORGE_RUNTIME} "${NATIVEFORGE_RUNTIME}")
  string(TOLOWER "${CMAKE_BUILD_TYPE}" type)
  set(ENV{NATIVEFORGE_BUILD_TYPE} "${type}")
  list(JOIN NATIVEFORGE_INCLUDE_DIRS ":" dirs)
  set(ENV{NATIVEFORGE_INCLUDE_DIRS} "${dirs}")
  list(JOIN NF_LIBRARY_DIRS ":" dirs)
  set(ENV{NATIVEFORGE_LIB_DIRS} "${dirs}")
  if(NF_BUILD_SYSTEM STREQUAL "MAKE")
    set(tool "${ANDROID_NDK}/prebuilt/${ANDROID_HOST_TAG}/bin/make")
  else()
    set(tool "${CMAKE_MAKE_PROGRAM}")
  endif()
  nf_run("${output}" "${tool}" -C "${output}" -j${jobs} ${NF_BUILD_ARGUMENTS} ${NF_BUILD_TARGET})
endif()

# --- The program ---

# Programs and shared libraries: ELF files of type 2 or 3, which object files are not.
function(nf_is_program result file)
  set(${result} FALSE PARENT_SCOPE)
  file(SIZE "${file}" size)
  if(size GREATER 64)
    file(READ "${file}" magic LIMIT 4 HEX)
    file(READ "${file}" kind OFFSET 16 LIMIT 1 HEX)
    if(magic STREQUAL "7f454c46" AND kind MATCHES "^0[23]$")
      set(${result} TRUE PARENT_SCOPE)
    endif()
  endif()
endfunction()

set(found "")
if(NF_PROGRAM_FILE AND EXISTS "${output}/${NF_PROGRAM_FILE}")
  set(found "${output}/${NF_PROGRAM_FILE}")
elseif(NF_BUILD_SYSTEM STREQUAL "MESON")
  set(kind "executable")
  if(shared)
    set(kind "shared library")
  endif()
  file(READ "${build}/meson-info/intro-targets.json" targets)
  string(JSON count LENGTH "${targets}")
  set(names "")
  if(count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(i RANGE ${last})
      string(JSON type GET "${targets}" ${i} type)
      string(JSON name GET "${targets}" ${i} name)
      if(type STREQUAL kind AND (NOT NF_RUN_TARGET OR name STREQUAL NF_RUN_TARGET))
        list(APPEND names "${name}")
        string(JSON found GET "${targets}" ${i} filename 0)
      endif()
    endforeach()
  endif()
  list(LENGTH names count)
  if(NOT count EQUAL 1)
    message(FATAL_ERROR "Which program should the app start? Set NF_TARGET in nativeforge/project.cmake to the name of a ${kind} of meson.build. Found: ${names}")
  endif()
else()
  file(GLOB_RECURSE files LIST_DIRECTORIES false "${output}/*")
  foreach(file IN LISTS files)
    nf_is_program(is_program "${file}")
    if(is_program AND (NOT found OR file IS_NEWER_THAN found))
      set(found "${file}")
    endif()
  endforeach()
endif()
if(NOT found)
  message(FATAL_ERROR "The build made no program. Set NF_PROGRAM_FILE in nativeforge/project.cmake to the file it writes.")
endif()
file(COPY_FILE "${found}" "${program}" ONLY_IF_DIFFERENT)
