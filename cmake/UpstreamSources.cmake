# SPDX-License-Identifier: AGPL-3.0-only
#
# Reads third_party/vital/MANIFEST.tsv and defines:
#   VCOMPAT_UPSTREAM_SOURCES       the translation units to compile: upstream's own
#                                  src/unity_build/{common,synthesis}.cpp (patched)
#   VCOMPAT_UPSTREAM_INCLUDE_DIRS  every closure directory that holds headers, plus third_party/
#
# Upstream 1.0.6 is compiled as unity translation units, and several upstream
# headers are not self-contained (they rely on the include order inside those
# units). We therefore compile the same units rather than each .cpp on its own.
# Configuration fails unless the unity units include every manifest-listed closure
# .cpp exactly once and nothing else, so only manifest files are ever compiled.

set(_vdir "${PROJECT_SOURCE_DIR}/third_party/vital")
file(STRINGS "${_vdir}/MANIFEST.tsv" _rows)
set(VCOMPAT_UPSTREAM_SOURCES "")
set(VCOMPAT_UPSTREAM_INCLUDE_DIRS "")
set(_closure_cpp "")
foreach(_row IN LISTS _rows)
  if(_row MATCHES "^#" OR _row STREQUAL "")
    continue()
  endif()
  string(REPLACE "\t" ";" _cols "${_row}")
  list(GET _cols 0 _path)
  list(GET _cols 3 _kind)
  set(_file "${_vdir}/${_path}")
  if(_kind STREQUAL "closure" OR _kind STREQUAL "unity")
    if(NOT EXISTS "${_file}")
      message(FATAL_ERROR "Manifest file missing from working tree: ${_path}")
    endif()
  endif()
  if(_kind STREQUAL "unity")
    list(APPEND VCOMPAT_UPSTREAM_SOURCES "${_file}")
  elseif(_kind STREQUAL "closure")
    get_filename_component(_name "${_file}" NAME)
    if(_path MATCHES "\\.cpp$")
      list(APPEND _closure_cpp "${_name}")
    elseif(_path MATCHES "\\.h$")
      get_filename_component(_dir "${_file}" DIRECTORY)
      list(APPEND VCOMPAT_UPSTREAM_INCLUDE_DIRS "${_dir}")
    endif()
  endif()
endforeach()
list(APPEND VCOMPAT_UPSTREAM_INCLUDE_DIRS "${_vdir}/third_party")
list(REMOVE_DUPLICATES VCOMPAT_UPSTREAM_INCLUDE_DIRS)
list(SORT VCOMPAT_UPSTREAM_INCLUDE_DIRS)

# Every closure .cpp exactly once across the unity units; nothing else included as .cpp.
set(_included "")
foreach(_unit IN LISTS VCOMPAT_UPSTREAM_SOURCES)
  file(STRINGS "${_unit}" _lines REGEX "^[ \t]*#[ \t]*include[ \t]*\"[^\"]+\\.cpp\"")
  foreach(_line IN LISTS _lines)
    string(REGEX REPLACE ".*\"([^\"]+)\".*" "\\1" _inc "${_line}")
    list(APPEND _included "${_inc}")
  endforeach()
endforeach()
list(SORT _included)
list(SORT _closure_cpp)
set(_unique "${_included}")
list(REMOVE_DUPLICATES _unique)
if(NOT _included STREQUAL _unique)
  message(FATAL_ERROR "A .cpp file is included more than once by the unity units")
endif()
if(NOT _included STREQUAL _closure_cpp)
  message(FATAL_ERROR "Unity units do not include exactly the manifest closure .cpp files.\n"
                      "included: ${_included}\nmanifest: ${_closure_cpp}")
endif()
list(LENGTH _closure_cpp _n)
message(STATUS "vcompat: ${_n} upstream closure .cpp files, compiled through ${VCOMPAT_UPSTREAM_SOURCES}")
