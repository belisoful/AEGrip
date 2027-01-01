# Fails when a file includes one of a layer above it (Docs/Layering.md).
#
#   cmake -DAEGRIP_ROOT=<repository> [-DAEGRIP_STAMP=<file>] -P cmake/AEGripCheckLayers.cmake
#
# - A layer includes only itself and the layers below it. AEGripLayers.cmake holds the order.
# - Only the bridge includes an Adobe header.
# - An adapter includes nothing of the bridge, no private header of the native layer, and nothing of
#   the other adapter. adapters/shared/ holds what both use.
# - No file includes a header of FxGrip, of OfxGrip, or of OpenFX.
#
# Every direct include is checked, so no file reaches a higher layer through another one.
cmake_minimum_required(VERSION 3.24)

if(NOT AEGRIP_ROOT)
  message(FATAL_ERROR "AEGRIP_ROOT names no repository")
endif()
include("${AEGRIP_ROOT}/cmake/AEGripLayers.cmake")

set(_adobe_header "(^|/)(AE_[A-Za-z0-9_]+|AEConfig|AEGP_[A-Za-z0-9_]+|AEFX_[A-Za-z0-9_]+|A|PT|entry|PrSDK[A-Za-z0-9_]+|PrGPU[A-Za-z0-9_]+|PrWin[A-Za-z0-9_]+|SP[A-Z][A-Za-z0-9_]+|DrawbotSuite|(Param|Smart|String)_Utils)\\.h$")
set(_sibling_header "^(ofxgrip|FxGrip|FxPlug)/|(^|/)ofx[A-Z][^/]*\\.h$")

# The layer of a file named by its path under include/aegrip/ or src/, without its extension.
function(_aegrip_layer _name _out)
  set(_layer "")
  if(_name IN_LIST AEGRIP_LAYER_STORES)
    set(_layer "stores")
  elseif(_name IN_LIST AEGRIP_LAYER_TOOLS OR _name MATCHES "^(gpu|inference|mac|win|core/fmm)/")
    set(_layer "tools")
  elseif(_name MATCHES "^ae/ui/")
    set(_layer "ae/effect")
  elseif(_name MATCHES "^raw/")
    set(_layer "ae/bridge")
  elseif(_name MATCHES "^(ae/[a-z]+|adapters/[a-z]+)/")
    set(_layer "${CMAKE_MATCH_1}")
  endif()
  set(${_out} "${_layer}" PARENT_SCOPE)
endfunction()

# A file's name in the layer lists, or empty for a file outside the two source roots.
function(_aegrip_layer_name _path _out)
  set(_name "")
  if(_path MATCHES "^(include/aegrip|src)/(.+)$")
    string(REGEX REPLACE "\\.[A-Za-z]+$" "" _name "${CMAKE_MATCH_2}")
  endif()
  set(${_out} "${_name}" PARENT_SCOPE)
endfunction()

# The place of a layer in the order, or -1.
function(_aegrip_rank _layer _out)
  string(REGEX REPLACE "^adapters/.*$" "adapters" _group "${_layer}")
  list(FIND AEGRIP_LAYER_ORDER "${_group}" _rank)
  set(${_out} "${_rank}" PARENT_SCOPE)
endfunction()

# What is wrong with a file of one layer that includes a file of another, or empty.
function(_aegrip_include_problem _layer _target_layer _target_path _out)
  set(_problem "")
  _aegrip_rank("${_layer}" _rank)
  _aegrip_rank("${_target_layer}" _target_rank)
  if(_target_rank EQUAL -1)
    set(_problem "a file of no layer")
  elseif(_target_rank GREATER _rank)
    set(_problem "${_target_layer}, a layer above")
  elseif(_layer MATCHES "^adapters/")
    if(_target_layer STREQUAL "ae/bridge")
      set(_problem "the bridge")
    elseif(_target_layer MATCHES "^adapters/" AND NOT _layer STREQUAL _target_layer AND NOT _target_layer STREQUAL "adapters/shared")
      set(_problem "the other adapter")
    elseif(_target_path MATCHES "^src/ae/")
      set(_problem "a private header of the native layer")
    endif()
  endif()
  set(${_out} "${_problem}" PARENT_SCOPE)
endfunction()

file(GLOB_RECURSE _files RELATIVE "${AEGRIP_ROOT}"
  "${AEGRIP_ROOT}/include/aegrip/*.hpp" "${AEGRIP_ROOT}/include/aegrip/*.h"
  "${AEGRIP_ROOT}/src/*.hpp" "${AEGRIP_ROOT}/src/*.h" "${AEGRIP_ROOT}/src/*.cpp" "${AEGRIP_ROOT}/src/*.mm")
list(SORT _files)

set(_problems "")
set(_names "")
foreach(_file IN LISTS _files)
  _aegrip_layer_name("${_file}" _name)
  list(APPEND _names "${_name}")
  _aegrip_layer("${_name}" _layer)
  _aegrip_rank("${_layer}" _rank)
  if(_rank EQUAL -1)
    list(APPEND _problems "${_file} belongs to no layer")
    continue()
  endif()
  get_filename_component(_folder "${_file}" DIRECTORY)
  file(STRINGS "${AEGRIP_ROOT}/${_file}" _lines REGEX "^[ \t]*#[ \t]*(include|import)[ \t]*[<\"]")
  foreach(_line IN LISTS _lines)
    if(NOT _line MATCHES "^[ \t]*#[ \t]*[a-z]+[ \t]*[<\"]([^>\"]+)[>\"]")
      continue()
    endif()
    set(_include "${CMAKE_MATCH_1}")
    set(_path "")
    if(_include MATCHES "^aegrip/")
      set(_path "include/${_include}")
    elseif(EXISTS "${AEGRIP_ROOT}/${_folder}/${_include}")
      # The path stays relative to the root. An absolute one can spell the root in another way, as Windows
      # does with short names, and then it matches no layer.
      cmake_path(SET _path NORMALIZE "${_folder}/${_include}")
    elseif(_include MATCHES "${_sibling_header}")
      list(APPEND _problems "${_file} (${_layer}) includes ${_include} (a sibling library)")
    elseif(_include MATCHES "${_adobe_header}" AND NOT _layer STREQUAL "ae/bridge")
      list(APPEND _problems "${_file} (${_layer}) includes ${_include} (an Adobe header)")
    endif()
    _aegrip_layer_name("${_path}" _target)
    if(_target STREQUAL "")
      continue()
    endif()
    _aegrip_layer("${_target}" _target_layer)
    _aegrip_include_problem("${_layer}" "${_target_layer}" "${_path}" _problem)
    if(NOT _problem STREQUAL "")
      list(APPEND _problems "${_file} (${_layer}) includes ${_include} (${_problem})")
    endif()
  endforeach()
endforeach()

foreach(_name IN LISTS AEGRIP_LAYER_TOOLS AEGRIP_LAYER_STORES)
  if(NOT _name IN_LIST _names)
    list(APPEND _problems "cmake/AEGripLayers.cmake lists ${_name}, which has no file")
  endif()
endforeach()

if(_problems)
  list(JOIN _problems "\n  " _text)
  message(FATAL_ERROR "The layers of Docs/Layering.md are broken:\n  ${_text}\n")
endif()
if(AEGRIP_STAMP)
  file(TOUCH "${AEGRIP_STAMP}")
endif()
