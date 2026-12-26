include(FetchContent)

FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# The layers of Docs/Layering.md. An include that points up fails the build.
file(GLOB_RECURSE _layered_files CONFIGURE_DEPENDS
  "${PROJECT_SOURCE_DIR}/include/aegrip/*.hpp" "${PROJECT_SOURCE_DIR}/src/*.hpp"
  "${PROJECT_SOURCE_DIR}/src/*.cpp" "${PROJECT_SOURCE_DIR}/src/*.mm")
set(_layers_stamp "${CMAKE_CURRENT_BINARY_DIR}/layers.stamp")
add_custom_command(OUTPUT "${_layers_stamp}"
  COMMAND ${CMAKE_COMMAND} "-DAEGRIP_ROOT=${PROJECT_SOURCE_DIR}" "-DAEGRIP_STAMP=${_layers_stamp}" -P "${PROJECT_SOURCE_DIR}/cmake/AEGripCheckLayers.cmake"
  DEPENDS ${_layered_files} "${PROJECT_SOURCE_DIR}/cmake/AEGripCheckLayers.cmake" "${PROJECT_SOURCE_DIR}/cmake/AEGripLayers.cmake"
  COMMENT "Checking the layers of Docs/Layering.md"
  VERBATIM)
add_custom_target(aegrip_layers DEPENDS "${_layers_stamp}")

# ---- aegrip_tools: no host model, no effect model, no Adobe include ----------------------------------

add_library(aegrip_tools STATIC
  core/Codec.cpp
  core/ColorGamut.cpp
  core/Digest.cpp
  core/Error.cpp
  core/FlatType.cpp
  core/Image.cpp
  core/JsonValue.cpp
  core/SharedCache.cpp
  core/StringTable.cpp
  core/Timecode.cpp
  core/Transform2D.cpp
  core/Types.cpp
  core/Uuid.cpp
  core/Value.cpp)
add_library(AEGrip::tools ALIAS aegrip_tools)
add_dependencies(aegrip_tools aegrip_layers)
target_include_directories(aegrip_tools PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(aegrip_tools PUBLIC AEGrip::options PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(aegrip_tools PUBLIC cxx_std_20)
find_package(Threads REQUIRED)
target_link_libraries(aegrip_tools PUBLIC Threads::Threads)

# ---- aegrip_ae: the native API. Only the bridge, a later target, includes Adobe's headers ------------

add_library(aegrip_ae STATIC
  ae/effect/Effect.cpp
  ae/effect/EffectDescriptor.cpp
  ae/effect/HostTime.cpp
  ae/effect/Instance.cpp
  ae/effect/ParamEdit.cpp
  ae/effect/Parameters.cpp
  ae/effect/PreRender.cpp
  ae/effect/RenderSnapshot.cpp
  ae/host/HostProfile.cpp
  ae/host/Quirks.cpp)
add_library(AEGrip::ae ALIAS aegrip_ae)
target_link_libraries(aegrip_ae PUBLIC AEGrip::tools)
