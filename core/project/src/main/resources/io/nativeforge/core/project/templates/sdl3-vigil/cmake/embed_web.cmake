# Writes the files of the web panel into a C++ source, so the program carries them:
#   cmake -DWEB=<folder> -DOUTPUT=<file.cpp> -P embed_web.cmake
cmake_minimum_required(VERSION 3.22)

file(GLOB_RECURSE files RELATIVE "${WEB}" "${WEB}/*")
list(SORT files)
set(type_html "text/html; charset=utf-8")
set(type_css "text/css; charset=utf-8")
set(type_js "text/javascript; charset=utf-8")
set(type_svg "image/svg+xml")

set(contents "")
set(table "")
set(number 0)
foreach(file IN LISTS files)
    string(REGEX REPLACE ".*[.]" "" extension "${file}")
    if(NOT DEFINED type_${extension})
        message(FATAL_ERROR "web/${file}: add the type of .${extension} files to cmake/embed_web.cmake")
    endif()
    file(READ "${WEB}/${file}" bytes HEX)
    string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
    string(APPEND contents "constexpr unsigned char kFile${number}[] = {${bytes}};\n")
    string(APPEND table "    {\"/${file}\", \"${type_${extension}}\", {reinterpret_cast<const char*>(kFile${number}), sizeof kFile${number}}},\n")
    math(EXPR number "${number} + 1")
endforeach()

file(WRITE "${OUTPUT}" "// Made from web/ by cmake/embed_web.cmake.
#include \"panel/web_files.h\"

namespace vigil::panel {
namespace {

${contents}
const WebFile kFiles[] = {
${table}};

}  // namespace

std::span<const WebFile> webFiles() { return kFiles; }

}  // namespace vigil::panel
")
