# 3.22 or newer; policies up to CMake 4.2 use their new behaviour.
cmake_minimum_required(VERSION 3.22...4.2)
project(@PROJECT_NAME@ LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Python with its headers and libpython. In NativeForge: the project's python package
# (Termux's CPython, installed on the first build). On a desktop: any CPython 3.9 or newer
# with its development files (python3-dev on Debian and Ubuntu).
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter Development.Embed)
execute_process(
    COMMAND ${Python3_EXECUTABLE} -c "import sys; print(sys.base_prefix)"
    OUTPUT_VARIABLE QUANTA_PYTHON_HOME OUTPUT_STRIP_TRAILING_WHITESPACE)

# Cython runs at build time only, to turn the .pyx files into C. In NativeForge it is the
# project's cython package, a runnable source tree that CMAKE_PREFIX_PATH points to; pip is
# not used on the phone. Elsewhere, when this Python does not have Cython, it is installed
# once with pip into QUANTA_CYTHON_DIR (outside the project and outside Python's own
# folders). The pinned version is a pure-Python wheel: no compiler needed for Cython itself.
set(QUANTA_CYTHON_VERSION_PIN "3.3.2")
set(QUANTA_CYTHON_DIR "$ENV{HOME}/.cache/quanta/cython-${QUANTA_CYTHON_VERSION_PIN}"
    CACHE PATH "Where Cython is installed when Python does not have it")
foreach(prefix ${CMAKE_PREFIX_PATH})
    if(EXISTS "${prefix}/share/cython/Cython/__init__.py")
        # NativeForge's cython package: cython.py and the Cython folder sit side by side, so
        # PYTHONPATH=<this folder> makes both "import Cython" and "python -m cython" work.
        set(QUANTA_CYTHON_DIR "${prefix}/share/cython")
        break()
    endif()
endforeach()

function(quanta_find_cython result)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "PYTHONPATH=${QUANTA_CYTHON_DIR}"
                ${Python3_EXECUTABLE} -c "import Cython; print(Cython.__version__)"
        RESULT_VARIABLE status OUTPUT_VARIABLE version
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(status EQUAL 0)
        set(${result} "${version}" PARENT_SCOPE)
    else()
        set(${result} "" PARENT_SCOPE)
    endif()
endfunction()

quanta_find_cython(QUANTA_CYTHON_VERSION)
if(NOT QUANTA_CYTHON_VERSION)
    message(STATUS "Cython not found: installing Cython ${QUANTA_CYTHON_VERSION_PIN} with pip (once)")
    set(pip_args install --disable-pip-version-check --no-input --only-binary=:all:
        --target "${QUANTA_CYTHON_DIR}" "cython==${QUANTA_CYTHON_VERSION_PIN}")
    if(DEFINED ENV{SSL_CERT_FILE})
        # The certificate bundle the IDE provides, rather than one pip may not find.
        list(APPEND pip_args --cert "$ENV{SSL_CERT_FILE}")
    endif()
    execute_process(COMMAND ${Python3_EXECUTABLE} -m pip ${pip_args} RESULT_VARIABLE status)
    quanta_find_cython(QUANTA_CYTHON_VERSION)
    if(NOT QUANTA_CYTHON_VERSION)
        message(FATAL_ERROR
            "Could not install Cython (pip exited with ${status}). It needs the internet once. "
            "Or install it yourself in the terminal: pip install cython")
    endif()
endif()
message(STATUS "Cython ${QUANTA_CYTHON_VERSION}, Python ${Python3_VERSION} (${QUANTA_PYTHON_HOME})")

# One C file per module. quanta.pyx also writes quanta.h, the header of its public API.
set(CYTHON_OUT ${CMAKE_BINARY_DIR}/cython)
file(MAKE_DIRECTORY ${CYTHON_OUT})
set(PYX_MODULES qnum qexpr qplot qbench quanta)
set(PXD_FILES ${CMAKE_SOURCE_DIR}/src/qexpr.pxd)
set(GENERATED)
foreach(module ${PYX_MODULES})
    set(outputs ${CYTHON_OUT}/${module}.c)
    if(module STREQUAL "quanta")
        list(APPEND outputs ${CYTHON_OUT}/quanta.h)
    endif()
    add_custom_command(
        OUTPUT ${outputs}
        COMMAND ${CMAKE_COMMAND} -E env "PYTHONPATH=${QUANTA_CYTHON_DIR}"
                ${Python3_EXECUTABLE} -m cython -3 --fast-fail
                -I ${CMAKE_SOURCE_DIR}/src -I ${CMAKE_SOURCE_DIR}/include
                -o ${CYTHON_OUT}/${module}.c ${CMAKE_SOURCE_DIR}/src/${module}.pyx
        DEPENDS ${CMAKE_SOURCE_DIR}/src/${module}.pyx ${PXD_FILES}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/src
        COMMENT "Cython: ${module}.pyx -> ${module}.c"
        VERBATIM)
    list(APPEND GENERATED ${CYTHON_OUT}/${module}.c)
endforeach()

# Generated code is not ours to lint, and it should be fast even in a Debug build.
set_source_files_properties(${GENERATED} PROPERTIES COMPILE_OPTIONS "-w;-O2")

# NativeForge runs the target named "main" (Build settings › CMake target).
add_executable(main src/main.c src/term.c ${GENERATED})
target_include_directories(main PRIVATE include ${CYTHON_OUT})
target_compile_definitions(main PRIVATE
    QUANTA_PYTHON_HOME="${QUANTA_PYTHON_HOME}"
    QUANTA_CYTHON_VERSION="${QUANTA_CYTHON_VERSION}")
target_link_libraries(main PRIVATE Python3::Python m)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    set_source_files_properties(src/main.c src/term.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
endif()
