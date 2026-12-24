# find_package(android-bridge CONFIG) for CMake projects: links nf::android.
get_filename_component(_nf_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
if(NOT TARGET nf::android)
  add_library(nf::android SHARED IMPORTED)
  set_target_properties(nf::android PROPERTIES
    IMPORTED_LOCATION "${_nf_prefix}/lib/libnfandroid.so"
    INTERFACE_INCLUDE_DIRECTORIES "${_nf_prefix}/include")
endif()
unset(_nf_prefix)
set(android-bridge_FOUND TRUE)
